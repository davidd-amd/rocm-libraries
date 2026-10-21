---
title: "Origami by example: 45 before-and-after design cases"
date: "2026-10-02"
lang: en
---

Origami is a **GPU kernel cost model and plan selector**. The most useful mental
model is the planning part of a database query optimizer: describe work, consider
ways to execute it, estimate their costs, and choose a plan. This explains both
what the library does today and how to give its growing customization points
clear responsibilities.

This catalog makes the [design proposal](design-followup-2026-10-02.html) concrete.
It contains 45 distinct scenarios, including useful behavior to preserve, current
defects to repair, and extension contracts to define. Begin with examples
[1](#e01), [4](#e04), [13](#e13), [20](#e20), [25](#e25), [31](#e31), and [38](#e38)
for a short tour.

**How to read the examples.** “Observed” means a current-library executable was
run for this catalog. “Source” means the behavior follows from inspected source,
without a new runtime reproduction. “Design risk” is a hypothetical use of the
current interface, not a claimed production incident. Every **after** is a proposed
contract, not an implemented Origami API. The snippets are pseudocode unless
identified as a companion program. Invented cost values illustrate behavior;
they are not GPU measurements.

The [verification section](#verification) states which programs ran, what they
checked, and the environment limitation on the full current-behavior probe.
The earlier [committee review](archive/design-review-2026-10-02.html) applies to the
underlying design proposal; it predates this expanded catalog.

## The mental model and its vocabulary

General matrix-matrix multiplication, or GEMM, computes a matrix product.
`M` and `N` describe the output dimensions; `K` is the dimension over which each
output accumulates products. A kernel is a GPU function. A tile is a block of
matrix work, and a workgroup is a group of GPU threads. A compute unit (CU)
executes those groups.

| Query-planner concept | Origami concept | Concrete example |
| --- | --- | --- |
| Logical query | Workload: what to compute | BF16 matrix multiplication, `M=N=1024`, `K=4096`, batch 1 |
| Available physical operators | Candidate kernels supplied by a caller | Tiles `256×256×32`, `128×128×64`, `64×64×64` |
| Physical execution plan | Kernel plus launch decisions | Candidate 17, grid 128, split 2, workspace reduction |
| Statistics and target costs | Hardware description and calibration | CU count, cache bytes, instruction cost, empirical coefficients |
| Estimated query cost | Predicted kernel latency | A cycle count or a reason this plan cannot be modeled |
| Plan selection and explanation | Ranking and diagnostics | Selected candidate ID, exact plan, cost, model/profile revision |
| Query executor | The calling backend | TensileLite or rocRoller retrieves and launches the actual kernel |

The analogy is bounded: Origami receives a candidate set rather than searching
arbitrary programs. Some launch decisions are currently derived inside prediction;
the proposal makes the plan explicit. The backend must be able to execute that
plan before selection can commit to it.

<figure>
<svg viewBox="0 0 1000 240" role="img" aria-labelledby="identity-title identity-desc" xmlns="http://www.w3.org/2000/svg">
<title id="identity-title">Origami's role between backend descriptions and execution</title>
<desc id="identity-desc">A backend supplies a workload and candidate kernels. Origami validates, plans, predicts and ranks. The backend executes the returned kernel and supported plan.</desc>
<defs><marker id="identity-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0L10 5L0 10Z" fill="#526170"/></marker></defs>
<rect x="15" y="48" width="230" height="112" rx="10" fill="#eef2f5" stroke="#526170"/>
<rect x="285" y="25" width="430" height="158" rx="10" fill="#e1f4f5" stroke="#087f8c" stroke-width="2"/>
<rect x="755" y="48" width="230" height="112" rx="10" fill="#eef2f5" stroke="#526170"/>
<g fill="#172b3a" font-family="system-ui,sans-serif" text-anchor="middle"><text x="130" y="83" font-size="19">Backend supplies</text><text x="130" y="114" font-size="16">workload + candidates</text><text x="130" y="140" font-size="16">hardware + limits</text><text x="500" y="61" font-size="21">Origami</text><text x="500" y="98" font-size="18">Validate → Plan → Predict → Rank</text><text x="500" y="137" font-size="16">ID + selected plan + estimated cost</text><text x="500" y="162" font-size="14">or structured rejection reasons</text><text x="870" y="83" font-size="19">Backend executes</text><text x="870" y="114" font-size="16">lookup selected ID</text><text x="870" y="140" font-size="16">launch supported plan</text></g>
<g stroke="#526170" stroke-width="2" marker-end="url(#identity-arrow)"><path d="M245 104H281"/><path d="M715 104H751"/></g>
<text x="500" y="221" text-anchor="middle" fill="#526170" font-family="system-ui,sans-serif" font-size="16">Proposed explicit boundaries; execution remains the backend's responsibility.</text>
</svg>
<figcaption>Figure 1. The plan-selector mental model makes ownership visible. An accepted model prediction alone does not prove a kernel can execute.</figcaption>
</figure>

For familiar C++ comparisons, **standard algorithms describe the ranking step**;
**LLVM cost models describe the estimation role**; **FFTW planning describes the
choice of an execution approach**. Blaze and Eigen are useful only as matrix-domain
comparisons: their public abstractions compute matrix results, while Origami's
selection API returns choices and predictions. This is why the strongest analogy
is a planner rather than a matrix-expression library.

## A. Describe the work and preserve identity

::: {.example}
### 01. Select a kernel rather than evaluate an expression {#e01}

**Input:** matrices A and B, plus a backend's candidate list. **Before: conceptual
misunderstanding**, not a defect in the implementation.

```text
Before mental model: Origami is like Blaze → expect C = origami(A * B).
After mental model:  Origami is a planner → describe(A, B), rank(candidates).
Output: selected kernel ID and predicted cost; backend computes C.
```

**Implication:** kernel generation, memory ownership and execution belong to the
backend. Prediction and selection have a smaller, testable responsibility.
Evidence: the [selection interface][public-api].
:::

::: {.example}
### 02. Give the workload a type that says what it means {#e02}

**Input:** a GEMM and an attention problem. **Before: source.** One `problem_t`
stores matrix sizes and attention query heads.

```text
Before: problem{size=(1024,1024,4096), q_heads=32}, model=gemm
After:  gemm_problem{m=1024,n=1024,k=4096,batch=1,...}
        attention_problem{query_heads=32,kv_heads=8,...}
Output: a model receives the workload family it explicitly supports.
```

**Implication:** an attention field cannot silently become irrelevant in a GEMM
call. The complete attention contract still needs its own design. Evidence:
[`problem_t`][types] and [attention dispatch][ranking].
:::

::: {.example}
### 03. Separate a kernel fact from a caller's choice {#e03}

**Input:** a `64×64×64` kernel; caller allows 16 MiB workspace and wants analytical
prediction. **Before: source.** These concerns share `config_t`.

```text
Before: config{tile,occupancy,workspace_size,prediction_mode,grid_selection,index}
After:  kernel{tile,occupancy,capabilities}
        limits{workspace=16 MiB}; planner{max_split=2}; model=analytical
Output: the same kernel description can be evaluated under different limits.
```

**Implication:** changing an experiment's budget need not change kernel identity.
Keep facts such as required workspace distinct from the available budget.
Evidence: [`config_t`][types].
:::

::: {.example}
### 04. Preserve the existing useful selection result {#e04}

**Input:** BF16 `Aᵀ×B`, `M=N=1024`, `K=4096`, batch 1; gfx942-style test profile
with 304 CUs, instruction shape `32×32×8`, occupancy 6, Stream-K off.
**Before: observed** by rerunning the existing worked-example executable.

| Candidate tile | Before: predicted cycles, rounded | After: proposed representation of that same result |
| --- | ---: | --- |
| `64×64×64` | 314.081 million | `{id:12, cost:314.081M cycles, plan:…, status:scored}` |
| `128×128×64` | 627.645 million | `{id:11, cost:627.645M cycles, plan:…, status:scored}` |
| `256×256×32` | 1,266.900 million | `{id:10, cost:1266.900M cycles, plan:…, status:scored}` |

**Implication:** a boundary extraction should preserve this ordering under identical
settings. IDs here are illustrative. No proposed implementation generated the
after column; it shows the desired representation. These are model predictions,
not measured GPU timings. [Full original input][worked-example].
:::

::: {.example}
### 05. Recover a backend object after filtering {#e05}

**Input:** backend solutions `[A,B,C]`; B is filtered out. **Before: design risk.**
TensileLite maintains corresponding solution and configuration vectors.

```text
Before risk: configs=[A,C], solutions=[A,B,C]; position 1 can mean C or B.
After:       candidates=[{id:101,A},{id:303,C}]
Output:      winner.id=303 → backend's ID map returns C.
```

**Implication:** the ID survives reordering. The adapter owns uniqueness checks and
object lifetimes; IDs alone do not make an incorrect map safe. This audit did not
reproduce a wrong solution recovery. Evidence: [TensileLite integration][tensile].
:::

::: {.example}
### 06. Return the launch choice along with the candidate {#e06}

**Input:** candidate 17 supports two launch plans. **Before: source.** Public
prediction results return a copied configuration and cost, not a dedicated launch
plan.

```text
Before: {config:17, latency:95} → downstream code may derive launch choices again.
After:  {id:17, plan:{split:2,grid:128,reduction:workspace}, cost:95 cycles}
Output: the caller knows exactly which supported plan was scored.
```

**Implication:** the chosen plan must also be supported by the backend launch path.
The numbers are invented; no backend divergence is asserted. Evidence:
[`prediction_result_t`][types] and [GEMM context construction][gemm].
:::

## B. Validate inputs and make units explicit

::: {.example}
### 07. Reject an incomplete default configuration at the boundary {#e07}

**Input:** `config_t{}`. **Before: observed** for `is_valid()`; the missing call in
ranking is source evidence.

```text
Before: config_t{}.is_valid() → false; rank_configs does not call this check.
After:  normalize(config_t{}) → invalid_input{field:"tile.m",value:0}
Output: an actionable error before division or launch arithmetic.
```

**Implication:** release builds need explicit validation rather than relying on
assertions. The probe intentionally does not send invalid dimensions into ranking.
Evidence: [probe][probe], [`is_valid`][types], [ranking][ranking].
:::

::: {.example}
### 08. Reject an unspecified type before it becomes negative bytes {#e08}

**Input:** output type left at `None`. **Before: observed** for type-to-byte
conversion; backend omission and cost use are source evidence.

```text
Before: data_type_to_bytes(None) → -0.125 bytes (invalid bits=-1, divided by 8).
After:  normalize({d_dtype:unspecified}) → invalid_input{field:"d_dtype"}
        normalize({d_dtype:bf16}) → output_element_bytes=2
```

**Implication:** an omitted type can introduce negative intermediates and invalid
conversions in output-cost arithmetic. Reject it before modeling. A model that
intentionally excludes output needs a named capability, not an invalid data type.
Evidence: [probe][probe], [rocRoller adapter][rocroller], [GEMM context][gemm].
:::

::: {.example}
### 09. Define zero-size work without dividing by zero {#e09}

**Input:** `M=0,N=128,K=64`. **Before: source/design risk.** Public entry points
lack a complete domain check; the original analyzer identified zero-divisor paths.

```text
Before: zero-size work can enter calculations that assume positive tile counts.
After proposed GEMM policy: classify empty output → no_work; no kernel selected.
Alternative model policy: unsupported{reason:"empty workload"}.
```

**Implication:** choose one documented API policy. `K=0` is a separate question
because an epilogue can still write output; do not equate it with `M=0`.
Evidence: [original validation findings][original], [Stream-K arithmetic][streamk].
:::

::: {.example}
### 10. Check multiplication before a size wraps {#e10}

**Input:** unsigned 64-bit dimensions with `M=2^63`, `N=4`.
**Before: design risk**, not a reproduced library failure.

```text
Before unchecked arithmetic: M*N in uint64 → 0 after wraparound.
After: checked_product(M,N) → invalid_input{reason:"element count overflow"}
Output: no workspace, grid or traffic estimate is derived from the wrapped value.
```

**Implication:** validating that each dimension is positive is insufficient.
Validate derived products and conversions too. The wraparound arithmetic is
defined for unsigned 64-bit integers; source expressions use size-dependent types.
Evidence: grid products in [GEMM][gemm] and [Stream-K][streamk].
:::

::: {.example}
### 11. Preserve cache-capacity units {#e11}

**Input:** hardware L2 capacity `4,000,000` bytes. **Before: source; suspected
model defect.** Attention multiplies the byte-valued capacity by 1024.

```text
Before call argument: 4,000,000 * 1024 = 4,096,000,000 bytes.
After: cache_fit(traffic_bytes, bytes{4,000,000})
Output: the cache calculation receives the intended capacity unchanged.
```

**Implication:** typed boundaries and unit tests catch a mismatch before ranking
regressions are interpreted. The effect on actual ranking still needs evaluation.
Evidence: [hardware construction][hardware], [attention cache calls][attention].
:::

::: {.example}
### 12. Normalize the CU budget once and retain its meaning {#e12}

**Input:** hardware has 304 CUs. **Before: source; useful behavior to preserve.**

```text
Before resolve_num_cus: requested 0 → 304; 80 → 80; 999 → 304.
After normalized limits: {requested:80,effective:80,physical:304}
Output: planner and predictor both use effective=80.
```

**Implication:** make “0 means all” and over-budget clamping explicit. Keep the
original request for explanation, and do not silently use all 304 CUs in a later
stage. Evidence: [`resolve_num_cus`][hardware] and [GEMM context][gemm].
:::

## C. Make plans explicit and respect capabilities

::: {.example}
### 13. Actually compare proposed splits {#e13}

**Input:** splits 1 and 2 are possible; illustrative costs are 120 and 95 cycles.
**Before: source defect.** The analytical loop passes the unchanged configuration
to prediction and unconditionally replaces its best split.

```text
Before: predict(config); predict(config); best_split=last_iteration.
After:  predict(plan{split:1})→120; predict(plan{split:2})→95.
Output: selected plan{split:2}, cost=95 cycles.
```

**Implication:** prediction accepts a fixed plan and never calls plan search.
Otherwise analytical grid selection can re-enter itself. The two after costs
illustrate the contract. Evidence: [`grid_analytical`][streamk].
:::

::: {.example}
### 14. Remove an over-budget plan before scoring it {#e14}

**Input:** workspace budget 4 MiB; split 1 needs 0, split 2 needs 8 MiB.
**Before: design risk.** Workspace and policy concerns share the configuration and
launch routines; this example does not claim that all current budget checks fail.

```text
Before interface: config mixes workspace values with grid selection.
After planning: split 1 → eligible; split 2 → resource_limit{8 MiB > 4 MiB}.
Output: score only split 1; retain split 2's rejection for explanation.
```

**Implication:** a faster hypothetical cost cannot override an execution budget.
Evidence: [workspace fields][types] and [launch selection][streamk].
:::

::: {.example}
### 15. Keep a planner from inventing unsupported reduction {#e15}

**Input:** a kernel only supports unsplit execution. **Before: design risk.** Raw
configuration fields can describe independently chosen scheduling options.

```text
Before representable request: kernel_without_reduction + split=2.
After: propose_plan(kernel,split=2) → unsupported{reason:"reduction unavailable"}
Output: a valid split=1 plan can still be considered.
```

**Implication:** capabilities constrain customization. A policy callback may propose
a plan, but shared validation decides whether the backend can enact it.
Evidence: [Stream-K/reduction fields][types].
:::

::: {.example}
### 16. Give plan search a visible limit {#e16}

**Input:** a latency-sensitive caller permits at most two split alternatives.
**Before: source.** Analytical grid dispatch passes a fixed split limit of 10,
further constrained by hardware.

```text
Before caller choice: grid_selection=analytical; search limit is internal.
After caller choice:  launch_options{maximum_split:2}
Output: only feasible splits within the explicit limit are generated.
```

**Implication:** search quality and selection overhead become an explicit trade-off.
Do not claim that a search over two alternatives is globally optimal.
Evidence: [`select_grid_size`][streamk].
:::

::: {.example}
### 17. Represent key/value heads in attention {#e17}

**Input:** 32 query heads and 8 key/value heads. **Before: source omission.** The
Python selector stores `kv_heads`, but the C++ problem cannot represent it.

```text
Before: attention(q_heads=32,kv_heads=8) → C++ problem carries q_heads only.
After:  attention_problem{query_heads:32,kv_heads:8,...}
Output: a capable model uses both; an incapable model returns unsupported.
```

**Implication:** accepting an argument must not imply support that the model lacks.
The proposed type does not itself make grouped-query attention accurate.
Evidence: [Python selector][selector], [`problem_t`][types].
:::

::: {.example}
### 18. Check a simulator's required backend information {#e18}

**Input:** Formocast selected for a candidate without TensileLite simulation data.
**Before: source structure/design risk.** Predictor mode and backend parameters are
independently representable.

```text
Before: config{prediction_mode:simulation,backend:empty} can be constructed.
After:  formocast.supports(candidate) → unsupported{missing:"tensile parameters"}
Output: no simulation cost is claimed for an incompletely described kernel.
```

**Implication:** model capability checks precede evaluation. This example does not
claim a particular current exception or crash. Evidence: [mode dispatch][gemm]
and [`backend_params_t`][types].
:::

## D. Make outcomes inspectable

::: {.example}
### 19. Retain rejection information beside successful results {#e19}

**Input:** A is model-rejected, B has an illustrative cost of 100 cycles.
**Before: source.** Rejected candidates are omitted when any candidate survives.

```text
Before result: [B:100]
After result:  ranked=[B:100]; rejected=[A:{resource_limit,"local memory"}]
```

**Implication:** callers can explain why A disappeared without enabling debug logs.
Keep rejection categories distinct; model rejection and backend executability are
different questions. Evidence: [`rank_configs`][ranking].
:::

::: {.example}
### 20. Make “all rejected” different from “very slow” {#e20}

**Input:** every candidate is rejected by the model. **Before: source.** Ranking
falls back to the rejected configurations with maximum-double latency.

```text
Before: [A:DBL_MAX,B:DBL_MAX] → select_config still returns a configuration.
After:  ranked=[]; rejected=[A:reason_A,B:reason_B]
Output: consumer chooses a separately validated fallback, or reports no choice.
```

**Implication:** the selection library must not disguise a lack of modeled results
as a feasibility guarantee. A legacy wrapper can preserve the old fallback policy
deliberately. Evidence: [fallback in ranking][ranking].
:::

::: {.example}
### 21. Keep NaN out of sorting {#e21}

**Input:** a model or future callback produces `NaN`. **Before: source/design
risk.** Ranking distinguishes rejection by equality to the maximum-double sentinel,
not by a finite-score check.

```text
Before classification: NaN != DBL_MAX → enters the scored collection.
After: validate_score(NaN) → model_failure{reason:"non-finite cost"}
Output: rank only finite, nonnegative scores.
```

**Implication:** a sort comparator needs consistent ordering. This example does
not assert a normal input currently produces NaN. Evidence: [ranking loop][ranking].
:::

::: {.example}
### 22. Explain an empty candidate list {#e22}

**Input:** `candidates=[]`. **Before: source.** Ranking throws a runtime error.

```text
Before: runtime_error("No configurations provided.")
After:  invalid_input{field:"candidates",reason:"empty candidate list"}
Output: the C++ or Python facade can format the same structured error.
```

**Implication:** exceptions can remain a convenience facade, while a structured
core result supports programmatic handling. Keep this separate from a nonempty
list whose candidates all fail prediction. Evidence: [ranking entry point][ranking].
:::

::: {.example}
### 23. Decide what requesting zero results means {#e23}

**Input:** `topk=0`. **Before: source.** `select_topk_configs` still calls ranking:
a nonempty input is evaluated before an empty result is returned; empty input throws.

```text
Before: topk(valid_candidates,0) → rank everything → [].
After proposed fast path: topk(any_candidates,0) → []; no prediction work.
```

**Implication:** this is a deliberate contract change, including error precedence.
Document whether zero results bypasses validation, and preserve the current rule
in a compatibility wrapper if needed. Evidence: [`select_topk_configs`][ranking].
:::

::: {.example}
### 24. Explain a score without inventing additive costs {#e24}

**Input:** a caller asks why a 120-cycle candidate lost to a 95-cycle candidate.
**Before: source.** The result holds latency and configuration; internal calculations
and debug output carry more context.

```text
Before: {latency:120,config:A}
After:  {id:A,cost:120,trace:{compute:80,memory:110,
                           composition:"max(compute,memory)+10"}}
Output: total=120, not the incorrect sum 80+110+10=200.
```

**Implication:** explanations must describe overlap, scaling and composition, not
pretend every modeled stage adds linearly. Numbers and formula are illustrative.
Evidence: [GEMM cost composition][gemm], [result type][types].
:::

## E. Define ranking and cache semantics

::: {.example}
### 25. Distinguish equality from prediction equivalence {#e25}

**Input:** copy a valid config; change occupancy from 6 to 1, workspace and grid
policy. **Before: observed.** Equality and hash still match.

```text
Before: a==b → true; a.hash()==b.hash() → true.
After:  same_kernel(a,b) may be true; prediction_key(a) != prediction_key(b).
Output: a cache cannot reuse a prediction solely because config equality matched.
```

**Implication:** candidate identity, kernel value equality and prediction-cache
identity need separate definitions. No current erroneous cache hit is claimed.
Evidence: [probe][probe] and [`config_t` equality/hash][types].
:::

::: {.example}
### 26. Include candidate-set context in prediction caching {#e26}

**Input:** the same ordinary-load candidate A, first alone and then with a
non-temporal-load alternative B. **Before: source.** For applicable shapes, the
presence of B can cause A to be model-rejected.

```text
Before risk: cache[A,problem,hardware] reused across {A} and {A,B}.
After key:  (...,non_temporal_a_available,non_temporal_b_available,...)
Output: changing the relevant availability flags changes the cached outcome key.
```

**Implication:** the initial extraction must preserve this set-dependent behavior.
Removing it is a separate model change. Evidence: [availability scan][ranking]
and [cache-hint rejection rules][gemm].
:::

::: {.example}
### 27. Specify exactly how near-best candidates are ordered {#e27}

**Input order:** A=101, B=100, C=103 cycles; fraction=0.01.
**Before: source.** Current ranking has internal near-best, arithmetic-intensity
and occupancy rules; these costs alone do not determine its final output.

```text
After experimental policy:
  exact sort → [B:100,A:101,C:103]
  anchored inclusive group c-100 <= 0.01*100 → [B,A]
  original input order inside group → [A:101,B:100,C:103]
```

**Implication:** “ranked” need not mean strictly increasing cost under a preference
policy. At fraction=0 only exact ties reorder; at best=0 only zero-cost candidates
group. This proposed policy is intentionally not legacy-equivalent.
Evidence: [reviewed experimental contract][proposal].
:::

::: {.example}
### 28. Rank candidates after choosing each candidate's best plan {#e28}

**Input:** A has plans costing 120 and 95; B has a plan costing 100.
**Before: design limitation.** The public input/result operates on configs, not
an explicit collection of alternative plans per candidate.

```text
Before naïve extension: ranking all three plans lists A twice.
After: best_plan_by_id → [A/p2:95,B/p1:100] → rank candidates.
Output: one winner per candidate, while retaining plan-level rejections.
```

**Implication:** “top two candidates” and “top two plans” are distinct operations.
Define tie order for equal-cost plans too. Evidence: [proposed result contract][proposal].
:::

::: {.example}
### 29. Count all batches when reporting throughput {#e29}

**Input:** `M=N=K=10`, batch 4, latency 1,000 cycles at 1 GHz.
**Before: source-derived arithmetic.** The current throughput helper omits batch.

```text
Before: 2*10*10*10 / 0.000001 seconds = 2 GFLOP/s.
After:  2*10*10*10*4 / 0.000001 seconds = 8 GFLOP/s.
Output: aggregate throughput covers all four matrix multiplications.
```

**Implication:** fixing the reporting calculation does not establish that predicted
latency is accurate or change its value. The supplied latency is illustrative.
Evidence: [`compute_perf_gflops`][ranking].
:::

::: {.example}
### 30. Avoid mixing incomparable model scores {#e30}

**Input:** A reports 100 “cycles”; B reports 90 with a different model or reference
clock. **Before: design risk.** Predictor mode can vary across configurations,
and public results carry no model revision or clock reference.

```text
Before unsafe inference: 90 < 100 → B is better.
After: rank one compatible model/profile snapshot;
       otherwise establish common units and calibration before comparison.
Output: either comparable costs or a documented incompatibility.
```

**Implication:** adding a unit label alone does not calibrate two models.
The current model combination is not proven incorrect by this hypothetical case.
Evidence: [prediction mode and result fields][types], [simulation dispatch][gemm].
:::

## F. Make calibration and runtime settings reproducible

::: {.example}
### 31. Override one coefficient without resetting another {#e31}

**Input:** resolved tile weight=2; a more-specific rule supplies only tail overhead=10.
**Before: source-derived values.** A default-constructed override has weight=1,
and `merge_with` copies it along with the explicit tail value.

```text
Before: merge({weight:2}, default_params_with_tail_10) → weight=1,tail=10.
After:  apply_patch({weight:2},{tail:10}) → weight=2,tail=10.
```

**Implication:** a patch must record field presence. Full resolved parameter
records cannot express absence reliably. Evidence: [merge implementation][heuristics]
and [defaults][heuristic-types].
:::

::: {.example}
### 32. Make an explicit zero different from an omitted field {#e32}

**Input:** inherited tail overhead=700 cycles. **Before: design constraint.** A
“copy only non-default values” convention cannot represent every intentional reset.

```text
After sparse patch {}          → tail remains 700.
After sparse patch {tail:0}    → tail becomes 0.
After sparse patch {tail:700}  → tail explicitly becomes 700.
```

**Implication:** zero and the model's default are valid supplied values. Use optional
fields or an explicit presence mask, not value comparison to infer intent.
The current implementation copies all fields; it does not implement the hypothetical
non-default convention. Evidence: [merge contract][heuristic-types], [schema][schema].
:::

::: {.example}
### 33. Resolve equally specific calibration rules deliberately {#e33}

**Input:** two matching same-priority rules assign tile weight=1.2 and 1.4.
**Before: source.** Current rule lookup sorts by specificity with no documented
secondary precedence for ties.

```text
After: conflicting same-priority assignments → profile_error{field:"weight"}.
       disjoint fields at the same priority → both apply.
       record rule IDs in (priority,UTF-8-bytewise-ID) order.
```

**Implication:** conflict handling is part of model semantics. A JSON schema can
validate the shape but needs a semantic resolver to enforce this rule.
Evidence: [heuristic lookup][heuristics], [calibration proposal][proposal].
:::

::: {.example}
### 34. Preserve the exact profile used for a result {#e34}

**Input:** session S begins with calibration revision 7; revision 8 is published
while S is scoring candidates. **Before: design risk.** Runtime settings and
heuristic lookup are accessed through shared objects.

```text
Before risk: A sees revision 7; B sees revision 8 → scores lack one context.
After: session owns immutable revision 7; new sessions may use revision 8.
Output: every S result records model revision and profile revision 7.
```

**Implication:** callbacks must honor snapshot immutability too. Revision strings
cannot prevent a callback from reading mutable external state. No current concurrent
update or race is asserted. Evidence: [shared options][types], [database][heuristics].
:::

::: {.example}
### 35. Parse environment settings into explicit options {#e35}

**Input:** `ANALYTICAL_GEMM_HEURISTICS_VARIANCE=garbage`. **Before: source.** Parsing
catches the error and returns the implementation default, 0.0.

```text
Before: malformed text → silent default variance=0.0.
After:  parse_options(env) → option_error{field:"variance",value:"garbage"}
        or legacy fallback with a retained warning and explicit resolved value.
```

**Implication:** reproducible experiments need the resolved settings and parse
outcome. Capture only recognized options; avoid dumping unrelated environment
contents. Evidence: [`read_heuristics_variance_from_env`][runtime].
:::

::: {.example}
### 36. Report when a forced tile filter matches nothing {#e36}

**Input:** force tile `128×128×64`, but only `64×64×64` is supplied.
**Before: source.** The force-pick option participates in rejection; the all-rejected
fallback can return candidates that did not match the requested tile.

```text
Before: mismatch → max latency → all-rejected fallback may return the mismatch.
After:  selection_filter{tile:128×128×64} → no_matching_candidate.
Output: explicit failure or an explicitly recorded consumer override.
```

**Implication:** a diagnostic force option should not silently look successful.
Keep this selection filter distinct from performance calibration.
Evidence: [option field][types], [model rejection][gemm], [fallback][ranking].
:::

## G. Accommodate extension without losing the contract

::: {.example}
### 37. Add a backend through a named adapter {#e37}

**Input:** a rocRoller kernel with known BF16 output. **Before: source.** The
current adapter populates A/B and instruction types but leaves C/D unspecified.

```text
Before: caller manually fills a general-purpose Origami record.
After:  from_rocroller(kernel,problem) → candidate + complete workload
        with d_dtype=bf16, supported launch choices, and stable candidate ID.
```

**Implication:** field completeness is the adapter's responsibility. The core can
validate the resulting records without knowing rocRoller classes. Conversion tests
must verify the backend's actual output and epilogue semantics.
Evidence: [rocRoller call site][rocroller].
:::

::: {.example}
### 38. Use tag_invoke only where generic adaptation earns its complexity {#e38}

**Input:** an independently owned external kernel type. **Before: design choice**,
not an existing Origami `tag_invoke` implementation.

```cpp
// First design: an explicit conversion is easy to find.
auto candidate = from_vendor_kernel(external);

// Possible later generic interface, still followed by core validation:
auto candidate = to_origami_candidate(external); // constrained CPO
```

**Implication:** a customization-point object (CPO) can optionally dispatch through
`tag_invoke`, but must return a known record and preserve validation. It does not
solve Python bindings or binary plugin compatibility. Require multiple real generic
users before adding the dispatch framework. [Decision record][proposal].
:::

::: {.example}
### 39. Keep Python and C++ requests semantically equivalent {#e39}

**Input:** a caller needs `stream_k=0` or `cache_hints_d=4`.
**Before: source.** These C++ fields are absent from the current Python binding.

```text
Before: a C++ request can express settings that the bound Python type cannot.
After:  Python supported_request → normalized C++ request → same field values.
Output: round-trip tests verify each supported public field and enum.
```

**Implication:** expose a coherent supported schema instead of assuming all internal
fields belong in Python. Adding a C++ field must trigger an explicit binding
decision. Evidence: [bindings][bindings] versus [C++ fields][types].
:::

::: {.example}
### 40. Run analytical use without device discovery {#e40}

**Input:** a CPU-only analysis tool has a saved hardware profile.
**Before: source.** Public hardware headers include HIP, and the header target
propagates `hip::host`.

```text
Before build: include hardware.hpp → require HIP development headers.
After build:  include profile.hpp → plain data; load a validated saved profile.
              optional hip_adapter supplies device discovery.
Output: analytical core can be built without the device-discovery dependency.
```

**Implication:** prove this with a no-HIP build. The new full probe encountered
this header dependency in the current environment; the types-only probe did not.
Evidence: [hardware header][hardware-header], [build targets][cmake].
:::

::: {.example}
### 41. Add an API without silently breaking binary callers {#e41}

**Input:** add structured status to an exported result type used by installed
consumers. **Before: design risk.** Changing a C++ record's layout can change the
binary interface even if its name stays the same.

```text
Before risky edit: append fields to prediction_result_t; reuse the old boundary.
After: add a new result type and entry point; old wrapper translates deliberately.
Output: migration can be tested with existing consumers before deprecation.
```

**Implication:** new symbols alone do not prove compatibility; inspect signatures,
layouts and packaging. A `std::function` callback is not a stable cross-toolchain
plugin ABI. Evidence: [public result][types], [migration proposal][proposal].
:::

::: {.example}
### 42. Keep logging observational and callbacks bounded {#e42}

**Input:** an observer records a rejection and then throws.
**Before: proposed-extension risk.** Origami has built-in logging, not the proposed
public observer callback.

```text
Before naïve callback design: observer failure aborts selection or changes state.
After: isolate observer failure; prohibit mutation of predictor inputs/state.
Output: selection remains the same; an optional observer-failure record is retained.
```

**Implication:** specify synchronous lifetime and exception rules. Captured objects
must live through the call; asynchronous execution needs a new ownership contract.
Evidence: [logger][logger], [reviewed callback rules][proposal].
:::

## H. Test and maintain the right abstractions

::: {.example}
### 43. Evaluate ranking quality separately from compilation {#e43}

**Input:** two candidates with measured times 10 and 20 microseconds; a model picks
the 20-microsecond candidate. **Before: testing limitation**, not a claim about
Origami's observed accuracy.

```text
Before evidence: model builds and predicts finite numbers.
After evaluation: selected/best measured latency = 20/10 = 2.0.
                 selection regret = (20-10)/10 = 100%.
Output: held-out evaluation reports selection quality, not just formula execution.
```

**Implication:** use actual measurements on supported hardware, separate calibration
and evaluation workloads, and report the distribution of errors. These invented
measurements illustrate a metric; they are not benchmark results. [Testing gaps][original].
:::

::: {.example}
### 44. Share a mathematical primitive only when its meaning matches {#e44}

**Input:** GEMM and attention both estimate cache fit. **Before: source/design
risk.** Similar cache-related code exists in both models, including the attention
unit discrepancy.

```text
Before: two helpers accept raw numeric capacities with implicit units.
After:  shared byte/count primitives; each model keeps its own access assumptions.
Output: common unit checks, while attention reuse differs from GEMM reuse.
```

**Implication:** textual similarity is insufficient reason to share a predictor.
Extract arithmetic with identical semantics, then keep workload-specific formulas
separate. Evidence: [GEMM][gemm], [attention][attention], [duplication analysis][original].
:::

::: {.example}
### 45. Give normal callers a smaller supported interface {#e45}

**Input:** an application wants one kernel choice; a researcher wants to experiment
with a cache formula. **Before: source.** The public interface exposes selection
operations alongside many model helpers.

```text
Before: both users depend on the same broad collection of public model details.
After:  application → supported selection API
        researcher  → explicitly experimental modeling API
Output: model internals can evolve under a stated compatibility policy.
```

**Implication:** document actual support levels before removing anything. Public
symbol counts alone do not tell which functions are unnecessary. Inventory real
callers and provide migrations. Evidence: [public interface][public-api] and
[original interface inventory][original].
:::

## Which examples should guide implementation first?

The [churn analysis](churn-analysis-2026-10-02.html) adds historical evidence for
these choices and shows how supported profile additions could become one-file
extensions without hiding tests, discovery or packaging work.

Start with [13](#e13), [6](#e06), and [20](#e20): fixed-plan prediction, a returned
plan, and structured rejection. Together they establish what was evaluated and
whether there was a usable modeled result. Add input and unit checks from
[7–12](#e07), then repair sparse calibration from [31–33](#e31).

Use [4](#e04), [12](#e12), [26](#e26), and the legacy policy described in
[27](#e27) to guard behavior that an extraction must preserve. Formula fixes and
new ranking policies should have separately reviewed result changes. The
customization decisions in [37–42](#e37) become easier once those semantics are
explicit.

## Verification and reproduction {#verification}

The examples refer to source version `413bdefb94ab43c65c944a345c7fdae123f53827`.
The catalog adds documentation and isolated example programs, not production
Origami changes.

The existing `/tmp/origami-example` executable was rerun against the original
isolated library and reproduced example 4's rounded ranking. The new
[current-behavior probe][probe] was compiled and run in `ORIGAMI_TYPES_ONLY` mode
to observe default validity, `None` byte size, equality and hash behavior. Its full
mode also contains ranking, merge, CU-budget, throughput, all-rejected and top-k
examples, but **that mode was not compiled or run**: the current environment's
`/opt/rocm/include` lacks `hip/hip_runtime.h`. Its expected behavior remains
source-derived, as labeled above. The installed Clang invocation also lacked
automatic standard-library header discovery; the types-only probe used GCC.

Using an already configured Origami build for its generated export header and
shared library, the types-only probe can be reproduced from the repository root:

```sh
g++ -std=c++17 -DORIGAMI_TYPES_ONLY \
  -Ishared/origami/include -I/tmp/swc-origami-20261001/build/include \
  shared/origami/docs/archive/examples/current-behavior.cpp \
  -L/tmp/swc-origami-20261001/build \
  -Wl,-rpath,/tmp/swc-origami-20261001/build -lorigami \
  -o /tmp/origami-current-types
/tmp/origami-current-types
```

Replace temporary build paths with a local configured build as needed. To use the
full probe, omit `-DORIGAMI_TYPES_ONLY` and supply the HIP development include path
and platform definitions required by that build.

The [proposed-behavior demonstrations](archive/examples/proposed-behavior.py) are executable
reference examples for selected after-contracts. They use invented costs and
ordinary Python data, not Origami's runtime or a future Python binding. Run them
with `python3 shared/origami/docs/archive/examples/proposed-behavior.py`.

The [C++17 interface experiment](archive/origami-api-sketch.cpp) remains compile-only.
Neither it nor the Python reference demonstrates a completed model implementation,
backend compatibility, or GPU ranking quality.

The types-only probe produced:

```text
default_config_valid=false
none_bytes=-0.125
different_model_fields_equal=true
different_model_fields_hash_equal=true
```

The proposed-behavior program ran successfully, checking the reference operations
used in examples 10, 13, 20, 21, 27, 28, 29, 31, 32, 33 and 43. The document
check found 45 example cards, 45 unique numbered anchors, 123 valid links and no
external asset dependencies. The HTML includes a local keyword filter; all
examples remain readable when JavaScript is disabled.
The browser check confirmed that searching for `tag_invoke` shows 1 of 45 examples.
The title, contents and filter layout were visually checked at 1400 × 1050;
mobile and print layouts were not visually reviewed.

To regenerate this self-contained HTML file:

```sh
pandoc shared/origami/docs/design-examples-2026-10-02.md --standalone --toc --toc-depth=2 --include-in-header=shared/origami/docs/archive/design-followup-style.html --include-after-body=shared/origami/docs/archive/design-examples-controls.html -o shared/origami/docs/design-examples-2026-10-02.html
```

[types]: ../include/origami/types.hpp
[public-api]: ../include/origami/origami.hpp
[ranking]: ../src/origami/origami.cpp
[gemm]: ../src/origami/gemm.cpp
[streamk]: ../src/origami/streamk.cpp
[hardware]: ../src/origami/hardware.cpp
[hardware-header]: ../include/origami/hardware.hpp
[attention]: ../src/origami/attention.cpp
[heuristics]: ../src/origami/heuristics.cpp
[heuristic-types]: ../include/origami/heuristics.hpp
[runtime]: ../src/origami/types.cpp
[bindings]: ../python/src/origami/bindings.cpp
[selector]: ../python/src/origami/selector.py
[logger]: ../src/origami/logger.cpp
[cmake]: ../CMakeLists.txt
[tensile]: ../../../projects/hipblaslt/tensilelite/include/Tensile/PredictionLibrary.hpp
[rocroller]: ../../../projects/hipblaslt/library/src/amd_detail/rocblaslt/src/rocroller/solution_selection.cpp
[proposal]: design-followup-2026-10-02.html
[original]: design-analysis-2026-10-01.html
[worked-example]: design-analysis-2026-10-01.html#today
[schema]: origami-calibration.schema.json
[probe]: examples/current-behavior.cpp
