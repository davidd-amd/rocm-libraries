---
title: "Origami future design: corrected divergent research"
date: "2026-10-03"
lang: en
---

This report collects ideas that could shape Origami's future design. Origami is
AMD's library that predicts GPU kernel cost and ranks candidate kernel
configurations. The report is divergent on purpose: it keeps competing
approaches side by side and does not rank technologies or propose a roadmap.

All ideas are grounded in the project brief
(`archive/deep-research-brief-2026-10-03.md`). The brief separates four kinds of input:
(A) the current implementation at commit `413bdefb94a`, (B) developer statements
from the 2026-10-02 meeting with transcript timestamps, (C) earlier design
proposals, and (D) unknowns. Card fields cite these as, for example,
"B: 14:46".

**Contents**

- 42 idea cards in six families. Each card separates the proposal from its
  evidence, conditions and limits, and first experiment. Experiment durations
  and benefits have not been validated.
- 8 cross-family combinations, 7 tensions between competing approaches, 16
  questions for the developers, and 15 gaps this study did not cover.
- 10 corrected evidence summaries, with their original claims and votes retained
  in the separate historical audit.
- A saved measurement of GEMM estimation-mode behavior, in the next section.
- Four [connected visual/code walkthroughs](design-walkthroughs-2026-10-03.html):
  workload ownership, prediction outcomes, plan identity, and staged evaluation.
  Each includes current source, a compiled alternative, and migration limits.

**How the cards were checked**

The original run assigned a checker to each card's principal sources. Some checks
used previously extracted text or abstracts rather than fresh full-text fetches.

- The original checker statuses were 7 `ok` and 35 `corrected`; even some `ok`
  cards had qualifications. All 42 now have edited reading versions incorporating
  corrections, with doubtful details removed or explicitly limited.
- All ideas are retained. Full original arguments, numbers, citations, and
  checker notes remain in the [historical audit](archive/research-2026-10-03/research-audit.html).
  That archive contains known errors and is not the corrected reading version.
- Original authors marked 158 of 208 source entries as read and 50 as recalled.
  These are source-entry counts, not unique-source or full-text-verification counts.
- The original negative-result check recorded 19 supporting, 7 partial, and
  4 unreachable verdicts over 30 entries. Qualifications now appear with the ideas.
- The eight combinations were rewritten from the full corrected reading versions.
  Original mechanisms truncated to 600 characters are no longer their input.

**Limits**

- Models wrote and checked the original material. The correction pass used those
  saved checks and local source evidence; it is not a fresh verification of every
  external source. Agreement between agents is not a confidence calibration.
- No proposed architecture has been validated against Origami. The WGM sweep
  measures current estimation behavior, and an earlier evaluator pilot remains
  anecdotal; neither establishes the proposed designs' benefit.
- Ryan Swann's Python DSL prototype was not available to this study, so no
  card describes its internals.

## Measured: GEMM estimation ignores candidate WGM; simulation consumes it

Workgroup mapping (WGM) is a candidate configuration field that sets how
workgroups are laid out over output tiles. Origami's analytical GEMM estimation
path predicts its own mapping. The Formocast simulation path consumes the supplied
mapping, so the conclusion is specific to estimation mode.

**Mechanism (from the code at `413bdefb94a`)**

- `predict_workgroup_mapping` (`src/origami/gemm.cpp:260`) computes its own
  mapping and never reads `config.workgroup_mapping`.
- `gemm.cpp:110` stores that predicted mapping in the evaluation context, and
  the latency code reads the context value (`gemm.cpp:1144`).
- `gemm.cpp:2621` dispatches simulation requests to Formocast. The assignment at
  `gemm.cpp:2765` supplies `config.workgroup_mapping` as simulation input, which
  `src/simulator/tensilelite/formocast_simulator.cpp:521` reads. It is not merely
  returned metadata.
- The attention model (`attention.cpp`) does read the candidate's value.

**Measurement**

The saved measurement used f16 and hardware descriptions for gfx942 and gfx950,
with default estimation-mode configurations. Origami was built from develop at
`413bdefb94a` in a container. These are CPU model evaluations, not measured GPU
latencies. The correction pass inspected the saved results without rerunning the
container experiment. See the [script, logs, and reproduction instructions](archive/research-2026-10-03/README.md).

- Candidates that differ only in WGM got bit-identical predicted latency in all
  reported estimation cases:
  - 24 single-candidate cases, each run with WGM values 1, 4, 8, 2, 16, -4
    and 0;
  - a full sweep over 200 problems x 4 transposes x 2 architectures, which
    covered 5,250,200 (tile, MFMA instruction shape, occupancy)
    groups, with zero groups differing.
- For these WGM-only ties, reversing the input order to 8, 4, 1 reverses the top 3.
- Some exact ties between different MFMA instruction shapes are also broken
  by input order. One example is on gfx950: tile 512x512x32 with 16x16x32
  versus 32x32x16, both at occupancy 2.

**Consequence for the ranking-regression baselines**

The baselines in `python/tests/baselines/rankings/` are generated with WGM
values 1, 4 and 8. In all 18,400 entries across 7 architectures, the top 3
are the same tile repeated with WGM 1, 4 and 8. A recorded top-5 therefore
contains at most 3 distinct tiles by that observation alone; the full baseline
inspection found at most 2 distinct macrotiles in each recorded top-five row.
WGM variants are not distinguished by estimation cost in the measured cases.
Other dtypes and simulation behavior were not executed in this measurement.

The modes also need a units audit before any proposed fidelity cascade:
estimation returns cycles, while the current Formocast wrapper returns
`perf.microSeconds`. Scores cannot be pooled as interchangeable raw numbers.

## Ideas that connect families

These connections organize the ideas; repetition is not evidence of correctness.

- Cost kinds and a typed Invalid result, after LLVM TargetTransformInfo: [F1-costmodels-1](#F1-costmodels-1), [F5-cpp-3](#F5-cpp-3)
- One model source evaluated by several interpreters or binding-time divisions: [F2-staging-1](#F2-staging-1), [F5-cpp-2](#F5-cpp-2), [F5-cpp-5](#F5-cpp-5)
- Statistical critical path (SSTA canonical forms, Clark's max): [F3-criticalpath-4](#F3-criticalpath-4), [F4-uq-2](#F4-uq-2), [F6-crossfield-1](#F6-crossfield-1)
- Plan diagrams and anorexic candidate-set reduction: [F2-staging-4](#F2-staging-4), [F6-crossfield-5](#F6-crossfield-5)
- Fidelity ladder or cascade triggered by ranking margin: [F1-costmodels-2](#F1-costmodels-2), [F3-criticalpath-7](#F3-criticalpath-7), [F4-uq-5](#F4-uq-5)
- Naming the binding constraint and its slack: [F2-staging-7](#F2-staging-7), [F3-criticalpath-1](#F3-criticalpath-1)
- Calibrating around the analytical model instead of replacing it: [F1-costmodels-4](#F1-costmodels-4), [F6-crossfield-2](#F6-crossfield-2), [F6-crossfield-3](#F6-crossfield-3)

## Evidence base after correction

These ten entries revise the earlier synthesis using the saved source checks and
the corrected cards. They are not a fresh vote or a complete new literature review.
Original claims, confidence labels, and verifier votes remain in the audit.

**E1 — Evaluate the decision, and define the score contract.** Selection regret
and best-in-top-k quality measure what a kernel selector does. Absolute prediction
error is a different metric. Published comparisons motivate evaluating both; they
do not establish that ranking loss always beats regression. Fusion needs costs
that compare and compose across kernels, which need not be calibrated wall time
if one coherent model supplies them. See [F1-costmodels-6](#F1-costmodels-6) and
[F3-criticalpath-6](#F3-criticalpath-6).

**E2 — Transfer is conditional.** The saved learned-cost-model studies show
architecture and workload transfer limits, with different data requirements.
One small out-of-distribution comparison favored an analytical model for tile
selection while favoring a learned model for fusion. This does not establish a
universal analytical-versus-learned ordering. Treat cold-start cost and supported
domains as experimental questions. See [F6-crossfield-3](#F6-crossfield-3).

**E3 — Hybrid models have precedents.** Hand-designed cost terms with learned
parameters and residual correction around an existing model are both established
approaches in the saved Halide and TenSet evidence. A ranking-loss fit of Origami
coefficients is a proposal, not a result those sources establish for this library.
See [F1-costmodels-4](#F1-costmodels-4) and [F6-crossfield-2](#F6-crossfield-2).

**E4 — A recent CUTLASS study is a bounded reference point.** The September 2026
Chandran et al. preprint reports 6.2% mean throughput regret for its best MLP,
6.4% for its best XGBoost, 17.3% for the heuristic top-one baseline, and 71.5% for
random selection. Exhaustive evaluation covers 17 shapes/68 groups on Hopper;
training covers a larger set. The best XGBoost uses MSE, and the best MLP uses
RankNet. These results neither establish cross-GPU transfer nor compare against
the vendor's full top-k-and-tune workflow. See [F1-costmodels-6](#F1-costmodels-6).

**E5 — Graph compilers can use relative but composable costs.** The XLA discussion
supports analytical fusion costing without requiring actual time estimates for
priority fusion. Comparing separately calibrated models or backends requires
an agreed scale. The original unverified tuned-overlap-coefficient detail is
omitted. See [F3-criticalpath-6](#F3-criticalpath-6).

**E6 — State overlap assumptions explicitly.** ECM provides a precedent for
architecture-specific composition of compute and memory-transfer costs. Whether
terms overlap is a modeling assumption evaluated against measurements, not a
generic consequence of nesting cache levels. See [F3-criticalpath-1](#F3-criticalpath-1).

**E7 — A graph period and a scheduling bound are different.** Max-plus analysis
provides steady-state periods for specified dataflow/event-graph models under
their assumptions. De Groote's transformation assumes fixed execution times and
unlimited auto-concurrency. Rau's `max(RecMII, ResMII)` is a scheduling lower bound
that need not be attainable. Resource circuits, finite-loop transients, and GPU
contention require additional modeling. See [F3-criticalpath-3](#F3-criticalpath-3).

**E8 — Symbolic maximization is supported; its cost and domain still matter.**
XADDs handle maximization by introducing decision nodes and reordering. Thus
`max` is not an unsupported primitive. Polynomial canonical forms and efficient
pruning have narrower assumptions; integer ceil/modulo, rational terms, and
nonlinear boundaries make a full Origami representation harder and can grow the
diagram. Linear/piecewise-linear parametric-query methods have their own domain
restrictions. Explore sampled or bounded subregions without claiming exact global
coverage. See [F2-staging-4](#F2-staging-4) and [F2-staging-5](#F2-staging-5).

**E9 — Shape-generic modeling is a useful staging precedent.** DietCode's abstract
supports a shared shape-generic search space and cost model. The more detailed
micro-kernel/adaptation decomposition is recorded in the earlier evidence run,
but was not re-established from the body by the card checks. Use that split as
a proposed design analogy until its details are rechecked. See [F5-cpp-4](#F5-cpp-4).

**E10 — The combinations below remain proposals.** Correcting citations and
assumptions does not validate a design's benefit to Origami. Compare alternatives
with concrete consumers and measurements, preserving approaches whose payoff is
still unknown.


## Idea families

### F1-costmodels: Compiler cost models, query optimizers, autotuning, algorithm selection

**Cards.**

- [F1-costmodels-1](#F1-costmodels-1) Cost kinds, explicit rejection reasons, and binding-term reports
- [F1-costmodels-2](#F1-costmodels-2) Consumer-selected evaluation effort and reusable measured results
- [F1-costmodels-3](#F1-costmodels-3) Inject measured intermediates to attribute model error
- [F1-costmodels-4](#F1-costmodels-4) Fit analytical coefficients against selection quality
- [F1-costmodels-5](#F1-costmodels-5) Use Origami to prune measured search or provide a prior
- [F1-costmodels-6](#F1-costmodels-6) Analytical predictions as features for a learned selector
- [F1-costmodels-7](#F1-costmodels-7) Reduced candidate sets and cautious learned steering

#### F1-costmodels-1: Cost kinds, explicit rejection reasons, and binding-term reports {#F1-costmodels-1}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, graph-compile, regression-testing, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-1) (historical text contains known errors).

**Proposal.** Let a consumer request a defined cost kind and receive either a
comparable score or a structured outcome. Separate resource rejection, unsupported
model domain, numerical failure, and policy exclusion. Return named component
costs when explanation is requested.

**Evidence.** LLVM TargetTransformInfo exposes separate throughput, latency,
code-size, and combined cost queries. InstructionCost represents invalidity
explicitly. Its normalization can be target-specific; the interface does not
establish universal units. In Origami, RF/LDS capacity checks in
`origami.cpp::compute_ranked_latency` log a rejection. The eight maximum-latency
returns in `gemm.cpp:2608–2680` instead include heuristic exclusion, forced tile
selection, small-problem preferences, and cache-hint preferences. The Dot2
preference is not proof that a kernel cannot run. Ranking already separates
accepted and rejected candidates and returns the rejected list when all fail.

**Conditions and limits.** Model acceptance and backend executability are separate
questions. Preserve the legacy fallback explicitly while adding a new interface.
The arithmetic possibility of scaling a maximum sentinel to infinity is not a
reproduced Origami failure. A typed result alone does not improve ranking quality.

**Experiment.** Annotate existing rejection sites without changing selection.
Count each outcome on baseline and real consumer candidate sets, check all-rejected
behavior, and compare rankings and CPU overhead. Then expose a second cost kind
only with a consumer that can define its units and comparison rule.

**Sources.** [LLVM TTI](https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Analysis/TargetTransformInfo.h),
[InstructionCost](https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Support/InstructionCost.h),
[llvm-mca](https://llvm.org/docs/CommandGuide/llvm-mca.html).

[Read this worked design as a separate page](design-walkthrough-outcomes-2026-10-03.html).

##### Worked design: Prediction outcomes: preserve evidence before applying policy {#outcomes-design-walkthrough .pilot-title}

**Worked design example · proposed alternative, not a production patch.**
The [attention walkthrough](design-walkthrough-attention-2026-10-03.html) lets a
workload supply its own evaluator. Its optional cost answers whether a usable
number was returned, but not why one was missing. A developer comparing
candidates needs that distinction: did a capacity check fail, does the model not
support the case, or did a selection preference exclude an interesting candidate?

At **9:04** in the October 2 meeting, Ryan separated cost from cycles. At
**14:46**, he discussed confidence and the cost of more detailed modeling.
Those uses need more evidence than a selected candidate alone. This example
preserves the model's outcome separately from the caller's selection decision.
It does not establish uncertainty estimates or replace capacity modeling.

###### 1. A missing estimate is not a slow estimate {#outcomes-boundary .pilot-step}

Suppose candidate 20 has a useful estimate but a caller's preference excludes it.
A diagnostic tool still wants to inspect that estimate. Conversely, a capacity
failure must not acquire a numerical cost because a caller relaxes a preference.
The following separation makes both cases representable.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="outcomes-flow-title outcomes-flow-desc">
<title id="outcomes-flow-title">Separate an unavailable estimate from a selection decision</title>
<desc id="outcomes-flow-desc">Current rejection causes share a maximum double sentinel. The proposal retains costs or failure reasons and records policy exclusion separately.</desc>
<defs><marker id="outcomes-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Separate an unavailable estimate from a selection decision</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller: compare candidates</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Capacity / model / policy</tspan><tspan x="260" dy="28.75">checks inside evaluation</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">double latency</tspan><tspan x="260" dy="28.75">or maximum-value sentinel</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Ranker tests the sentinel</tspan><tspan x="260" dy="28.75">all-rejected fallback</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Candidate ordering</tspan><tspan x="260" dy="28.75">reason not in the score</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller: compare candidates</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Evaluator reports</tspan><tspan x="780" dy="28.75">cost or CannotEstimate</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Structured result</tspan><tspan x="780" dy="28.75">reason retained</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller policy decides</tspan><tspan x="780" dy="28.75">allow or exclude</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Selection + evidence</tspan><tspan x="780" dy="28.75">no fabricated cost</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#outcomes-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Different causes converge on one number.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Keep model evidence separate from preference.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show evaluation flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>Different reasons currently converge on one numeric sentinel. The
proposal retains model evidence separately from selection preference. Obtaining
extra diagnostic evidence can require work that ordinary selection skips.</figcaption>
</figure>

###### 2. Where today's result loses the distinction {#outcomes-current .pilot-step}

The excerpts below come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
Resource-capacity checks return `kRejectedLatency`, defined at
`origami.cpp:624` as the maximum representable `double`:

`src/origami/origami.cpp:632–656` — exact excerpt:

```cpp
double compute_ranked_latency(const problem_t& problem,
                              const hardware_t& hardware,
                              const config_t& config,
                              model_t model,
                              bool non_temporal_a_available = true,
                              bool non_temporal_b_available = true) {
  if (model == model_t::attention) {
    if (!attention::check_rf_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "Register File (RF) capacity exceeded");
      return kRejectedLatency;
    }
    if (!attention::check_lds_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "LDS capacity exceeded");
      return kRejectedLatency;
    }
    return attention::compute_total_latency(problem, hardware, config);
  }

  if (!gemm::check_lds_capacity(hardware, config.mt, problem.a_dtype, problem.b_dtype)) {
    log_config_rejection(config, "LDS capacity exceeded");
    return kRejectedLatency;
  }
  return gemm::compute_total_latency(
      problem, hardware, config, non_temporal_a_available, non_temporal_b_available);
}
```

Compare that with these branches inside GEMM evaluation. A matched rejection
heuristic and a caller-forced tile preference also return the maximum `double`:

`src/origami/gemm.cpp:2604–2617` — exact excerpt:

```cpp
  // Heuristic-driven kernel rejection (e.g. subtile kernels with small K).
  // When a matching heuristic marks the config as rejected, report the maximum
  // latency so rank_configs() drops the kernel from selection entirely.
  if (get_heuristic_params(problem, hardware, config).reject) {
    return std::numeric_limits<double>::max();
  }

  // ANALYTICAL_GEMM_PICK: force a specific MT size for solution selection.
  {
    const auto& pick = runtime_options::get().gemm_pick;
    if (pick.m > 0 && (config.mt.m != pick.m || config.mt.n != pick.n || config.mt.k != pick.k)) {
      return std::numeric_limits<double>::max();
    }
  }
```

The shared helper can log a reason, but that reason is not part of the numeric
result consumed by ranking. The second excerpt also shows why “rejected” cannot
uniformly mean “physically impossible to execute.” Preferring a particular tile
and failing a capacity model are different judgments.

The caller partitions results using the sentinel and applies its legacy
all-rejected fallback:

`src/origami/origami.cpp:683–700` — exact excerpt:

```cpp
  for (auto& config : configs) {
    const double latency = compute_ranked_latency(
        problem, hardware, config, model, non_temporal_a_available, non_temporal_b_available);

    if (latency != kRejectedLatency) {
      valid_configs.push_back({latency, std::cref(config)});
    } else {
      invalid_configs.push_back({latency, std::cref(config)});
    }
  }

  // Fallback: when the analytical model rejected every candidate, rank the
  // invalid configs so the caller still gets a usable kernel rather than failing.
  if (valid_configs.empty()) { valid_configs = std::move(invalid_configs); }

  std::stable_sort(valid_configs.begin(), valid_configs.end(), [](const auto& a, const auto& b) {
    return a.latency < b.latency;
  });
```

That fallback preserves a selection path for existing callers. However, after
different reasons become the same number, a diagnostic tool cannot reconstruct
them from the returned cost. Wrapping that `double` in a new type would not
recover information already lost.

###### 3. Return evidence; record selection policy separately {#outcomes-alternative .pilot-step}

The alternative refines the attention example's `optional<RelativeCost>`.
It returns either an estimate or a named reason that this model cannot estimate
the candidate. A separate field says whether the selection policy permits it:

```cpp
struct Cycles {
    double value;
};

struct Estimate {
    Cycles cost;
};

enum class CannotEstimate { capacity, unsupported, invalid_number };
using Evaluation = std::variant<Estimate, CannotEstimate>;

enum class SelectionRule { allow, exclude_by_policy };

struct CandidateReport {
    std::size_t id;
    Evaluation evaluation;
    SelectionRule selection;
};
```

`CannotEstimate::capacity` means this model's capacity check failed; it is not a
universal proof about every possible kernel implementation. `unsupported` is
not a claim that a candidate is slow. Outcome kinds form a closed set with shared
meanings, while evaluator implementations can remain open.

`Cycles` makes the intended unit explicit. This matters because current
estimation uses cycles while the Formocast wrapper returns `perf.microSeconds`
(`gemm.cpp:2785`). This example does not convert units. A production interface
needs a declared cost kind and model context; types alone cannot make
independently calibrated models comparable.

This factory validates numeric input when creating an estimate:

```cpp
Evaluation estimate_cycles(double value) {
    if (!std::isfinite(value) || value < 0.0) {
        return CannotEstimate::invalid_number;
    }
    return Estimate{Cycles{value}};
}
```

It is for a new evaluator that reports failures explicitly. It cannot blindly
reinterpret old returns: a maximum-`double` sentinel is finite, and its cause
has already been lost. A legacy adapter must recognize that sentinel and report
an explicitly unknown legacy reason unless the original branch is instrumented.

###### 4. Select without rewriting the evidence {#outcomes-policy .pilot-step}

The selection function considers only available estimates that policy allows.
Changing the policy cannot create a missing estimate, and excluding a candidate
does not overwrite a cost already obtained:

```cpp
std::optional<std::size_t> choose_lowest(const std::vector<CandidateReport>& reports) {
    const CandidateReport* best = nullptr;
    for (const auto& report : reports) {
        const auto* estimate = std::get_if<Estimate>(&report.evaluation);
        if (!estimate || report.selection != SelectionRule::allow) continue;
        if (!best || estimate->cost.value < std::get<Estimate>(best->evaluation).cost.value) {
            best = &report;
        }
    }
    return best ? std::optional<std::size_t>{best->id} : std::nullopt;
}
```

This is a lowest-cost example, not Origami's full near-best ordering sequence.
Numeric input in the example passes through `estimate_cycles`; a production
interface would also prevent or validate direct construction of malformed
estimates. Candidate IDs must be unambiguous within the request.

In Iglberger's terms, a replaceable policy varies how selection is performed;
the evaluator supplies evidence rather than that preference. The
`std::variant` represents closed outcome alternatives, not a requirement that
all model implementations belong to a central enumeration.

###### 5. Change a preference and keep the explanation {#outcomes-result .pilot-step}

The executable supplies four **invented diagnostic results**, not measurements:

| Candidate | Model result | Initial selection rule |
| --- | --- | --- |
| 10 | 100 cycles | Allow |
| 20 | 90 cycles | Exclude by policy |
| 30 | Capacity check failed | Allow, but no estimate |
| 40 | Unsupported by the model | Allow, but no estimate |

With the preference enabled, candidate 10 wins and 20's cost remains inspectable.
Relaxing the preference selects 20 without rerunning the model. Candidates 30
and 40 remain unavailable and retain different explanations.

```text
policy enabled: selected=10 excluded_cost=90
policy disabled: selected=20
all unavailable: no selection; capacity and unsupported remain distinct
```

Assertions also cover empty input, equal zero costs, and invalid numeric values.
The demonstrated capability is an explainable change of selection rule over
preserved results. It does not prove every legacy policy can move after evaluation
without affecting behavior or overhead. Some current policies avoid expensive
work; diagnostic requests may need to pay for evidence normal selection skips.

###### 6. Migration and choices still open {#outcomes-migration .pilot-step}

Keep the existing numeric API and all-rejected fallback for existing consumers
while adding diagnostic results alongside it. Instrument rejection branches
before claiming their reasons are recoverable. Determine whether each branch
means capacity failure, unsupported modeling, invalid input, or preference;
do not infer its meaning solely from the shared sentinel.

The new example returns no selection when no permitted estimate exists. It must
not replace the legacy fallback without a compatibility adapter and tests.
Whether the caller may still launch a candidate is a backend capability question,
not answered by the absence of a model estimate.

A larger result may need model/profile identity, validity domains, uncertainty,
or component costs. Add each with defined semantics. A calibrated confidence
interval is not a deterministic bound on true cost.

The payoff is specific: a model can say what happened without forcing that
statement to double as selection policy. The next walkthrough asks
[which plan was actually evaluated](design-walkthrough-plans-2026-10-03.html).

###### 7. Reproduce the example {#outcomes-reproduce .pilot-step}

The complete C++17 program and assertions are in
`archive/research-2026-10-03/walkthrough-outcomes/example.cpp`. Displayed fragments are
extracted from that source. The same directory contains editable Excalidraw and
inline SVG diagrams. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).


#### F1-costmodels-2: Consumer-selected evaluation effort and reusable measured results {#F1-costmodels-2}

*Underlying technique label from original run:* established | *Proposed uses:* runtime-selection, offline-development, regression-testing, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-2) (historical text contains known errors).

**Proposal.** Offer a choice between cheap estimation, a more detailed model,
and measured tuning, with reusable results keyed by the complete request and model
identity. Establish the ordering of these choices experimentally; calling one
“higher fidelity” does not make it more accurate.

**Evidence.** FFTW provides planner effort modes and saved wisdom. This is an
analogy: FFTW_ESTIMATE is not Origami's analytical hardware model. NVIDIA's
heuristics/CUTLASS report describes 16 candidates reaching 96% of exhaustive-search
peak on H100 for Llama 3 405B in about 150 minutes versus more than 700 minutes;
its B200/DeepSeek-R1 example reports 99% and more than 5× faster build and tuning.
These are workload-specific reports, not an Origami result. hipBLASLt documents
same-library-version serialization of heuristic results and offline tuning files.

**Conditions and limits.** A compiled kernel name is not full solution identity:
changed GSU, WGM, or StaggerU defaults can evade name-based validation. Include
effective configuration, library/model/profile versions, candidate-set context,
and relevant measurement conditions in reuse keys. Origami estimation reports
cycles while its Formocast wrapper returns microseconds; establish a common scale
before comparing models. Saved measurements also become stale when conditions change.

**Experiment.** On one supported consumer, plot selection regret against total
selection/tuning time for each effort choice. Test reuse after changing defaults
and versions, and measure whether Formocast adds useful information before making
it a mandatory intermediate stage.

**Sources.** [FFTW wisdom](https://www.fftw.org/fftw3_doc/Words-of-Wisdom_002dSaving-Plans.html),
[NVIDIA heuristics study](https://developer.nvidia.com/blog/improving-gemm-kernel-auto-tuning-efficiency-on-nvidia-gpus-with-heuristics-and-cutlass-4-2/).

#### F1-costmodels-3: Inject measured intermediates to attribute model error {#F1-costmodels-3}

*Underlying technique label from original run:* emerging | *Proposed uses:* offline-development, regression-testing, runtime-selection

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-3) (historical text contains known errors).

**Proposal.** Partition the model into intermediate estimates and their cost
composition. Replace one group at a time with measured or independently estimated
values, then compare the original coefficients with refitted coefficients. Use
the resulting changes in selection regret to locate modeling work worth doing.

**Evidence.** Leis and colleagues already crossed estimated versus true
cardinalities with three cost models in Figure 8. That qualitative cost/runtime
comparison is a factorial design. Their quantified error and plan-runtime
comparisons used true cardinalities. Thus the factorial is prior art; applying
grouped attribution and a refit arm to Origami would be the new work. The paper's
error-cancellation example concerns bias within cardinality estimation, not a
demonstration that injecting true counts worsens plan runtime.

**Conditions and limits.** It is a hypothesis that Origami's empirical coefficients
compensate for biased intermediate estimates, so changing an estimate alone could
worsen selection. Counters must measure the modeled quantity at matching scope;
an aggregate cache-hit rate is not automatically a per-workgroup oracle. Coupled
intermediate groups make attribution depend on the experimental design.

**Experiment.** Use a small, stratified shape set and a few leading candidates.
First establish which intermediates can actually be measured. Compare original,
injected, and injected-plus-refitted models on held-out shapes. Record both
component error and selected-kernel regret, retaining cases where they disagree.

**Sources.** [How Good Are Query Optimizers, Really?](https://www.vldb.org/pvldb/vol9/p204-leis.pdf),
[rocprofiler-compute](https://rocm.docs.amd.com/projects/rocprofiler-compute/en/latest/).

#### F1-costmodels-4: Fit analytical coefficients against selection quality {#F1-costmodels-4}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-4) (historical text contains known errors).

**Proposal.** Keep the analytical equations and fit a bounded set of empirical
coefficients to measured candidates. Compare direct black-box search, regression
loss, ranking loss, and regret-aware objectives. Introduce a differentiable
surrogate only if direct fitting is too costly.

**Evidence.** DiffTune fits parameters of llvm-mca through a learned differentiable
surrogate. Its simulated training dataset contains 2,301,110 blocks, ten times the
230,111-block training set, and is traversed six times. The original card's
23-million-block count was wrong. uiCA provides evidence for the importance of
detailed front-end and execution modeling; its comparisons with a simple baseline
verified here cover Skylake and Haswell, not every microarchitecture. Neither
study establishes the right fitting method for Origami.

**Conditions and limits.** Count the actual tunable parameters before importing
DiffTune's machinery. A ranking objective can improve selections while degrading
cross-kernel cost comparability. Preserve physically meaningful bounds, separate
architecture facts from fitted parameters, and record fitting data and model
versions. Do not train on rejection sentinels as if they were measured latencies.

**Experiment.** Fit a small coefficient subset on one architecture, holding out
shape families and candidate configurations. Compare against unchanged Origami
using selection regret, tail regressions, absolute error where relevant, and
fitting cost. Report which coefficients are identifiable from the data.

**Sources.** [DiffTune](https://arxiv.org/abs/2010.04017),
[uiCA](https://arxiv.org/abs/2107.14210), [BHive](https://github.com/ithemal/bhive).

#### F1-costmodels-5: Use Origami to prune measured search or provide a prior {#F1-costmodels-5}

*Underlying technique label from original run:* emerging | *Proposed uses:* graph-compile, library-build, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-5) (historical text contains known errors).

**Proposal.** Where a consumer already benchmarks candidates, use Origami to
propose a smaller pool or initialize an adaptive search. Retain a baseline
candidate and measure quality versus the entire tuning budget, including compile
and measurement time.

**Evidence.** The saved research includes an Inductor source snapshot with unknown
upstream commit; it is not evidence of the current deployed implementation.
Its gates include static M/N/K and an installed Origami package. The separate
PyTorch PR 196714 experiment reports 25 cases, 150 runs, and 20 active cases,
with the stock default appended as a safety candidate. The requested changes were
from human maintainer @jansel, not a bot. These observations do not establish that
the PR is merged. NVIDIA's 104% result compares static clusters against a
precompiled dynamic-cluster baseline; it is not evidence of a larger search space
being explored under a fixed budget.

**Conditions and limits.** Pin the actual consumer revision before describing
deployment. Reducing candidate count changes the budget; distinguish equal-budget
comparisons from fixed-pool comparisons. Keep unsupported shapes, missing models,
and prediction exceptions visible instead of silently treating them as successes.

**Experiment.** Replay an existing exhaustive tuning matrix. Compare Origami top-k,
stock candidates, random selection, and an adaptive prior at several budgets.
Include default fallback, failed compilation, model overhead, and held-out shapes.

**Sources.** [PyTorch PR 196714](https://github.com/pytorch/pytorch/pull/196714),
[NVIDIA heuristics/CUTLASS study](https://developer.nvidia.com/blog/improving-gemm-kernel-auto-tuning-efficiency-on-nvidia-gpus-with-heuristics-and-cutlass-4-2/).

#### F1-costmodels-6: Analytical predictions as features for a learned selector {#F1-costmodels-6}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, regression-testing, offline-development, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-6) (historical text contains known errors).

**Proposal.** Treat Origami's component estimates as candidate features and learn
a re-ranker. Compare the result with a single best candidate, an exhaustive
per-shape oracle, and Origami itself. A regret-weighted training loss is one
experimental option, not a prerequisite.

**Evidence.** The CUTLASS study by Chandran, Rinderer, Budanaz, Calotoiu, Copik,
and Hoefler (arXiv, 2026-09-28) tests both regression and ranking objectives.
Its best XGBoost result, 6.4% mean throughput regret, uses pointwise MSE; its best
MLP, 6.2%, uses RankNet. These do not establish a regret-weighted loss. The
17-shape/68-group scope describes exhaustive evaluation; training used 593 base
shapes/2,372 groups. The analytical score had 63.7% mean regret versus 71.5% for
random choice. Reported transfer is across precisions on the same GPU, not across GPUs.

**Conditions and limits.** Throughput regret is `1 - throughput_selected /
throughput_best`; for the same workload it equals `1 - latency_best /
latency_selected`. Do not invert that interpretation. Define any alternative
latency-regret or closed-gap metric explicitly, including zero-denominator cases.
Avoid attributing the 10.7% to 6.4% feature improvement solely to ranking losses.

**Experiment.** Compare structural features with structural-plus-Origami features
under the same train/test split and model capacity. Test MSE, RankNet, and an
explicit regret objective separately. Measure feature extraction and dispatch
overhead as well as held-out selection quality.

**Sources.** [ASlib](https://arxiv.org/abs/1506.02465),
[Hardware-Aware Features for CUTLASS Kernel Selection](https://arxiv.org/abs/2609.35587).

#### F1-costmodels-7: Reduced candidate sets and cautious learned steering {#F1-costmodels-7}

*Underlying technique label from original run:* emerging | *Proposed uses:* library-build, runtime-selection, regression-testing, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F1-costmodels-7) (historical text contains known errors).

**Proposal.** Build a small candidate set whose best member stays near the measured
oracle on a defined workload sample. Add a learned steering policy with an
explicit default when evidence is insufficient. Treat neighbourhood checks as a
proposed GPU adaptation, not a proof over all shapes.

**Evidence.** Harish D., Pooja N. Darera, and Jayant R. Haritsa's plan-diagram work
uses greedy set-cover-style reduction. It does not promise an exactly smallest
set. Bao reports approximately 50% and 40% reductions on its Stack and Corp
datasets respectively, each in cost and workload latency. For IMDb on an N1-16 VM
against PostgreSQL, cost fell from `$4.60` to `$2.20`; the comparison against a
commercial system was about 20%. Kepler is titled *Robust Learning for Faster
Parametric Query Optimization*; its detailed uncertainty/fallback mechanism was
not confirmed in the saved check.

**Conditions and limits.** A bound on sampled measured points is not a bound on
unseen shapes. SEER's parameter-space safety analysis is stronger than testing a
few neighbouring M/N/K values. Keep unavailable source details as leads. Candidate
removal can also change Origami's cache-hint context, so re-evaluate the reduced
request rather than assuming scores stay fixed.

**Experiment.** Reduce a measured shape/candidate matrix at several tolerance
levels, then test neighbouring and held-out shapes. Compare greedy selection,
simple diversity rules, and unchanged top-k, reporting both average and worst
observed regret and failures outside the sampled domain.

**Sources.** [Anorexic plan diagrams](https://www.vldb.org/conf/2007/papers/research/p1081-d.pdf),
[Robust plan reduction](http://www.vldb.org/pvldb/vol1/1453976.pdf),
[Bao](https://arxiv.org/abs/2004.03814), [Kepler](https://arxiv.org/abs/2306.06798).

### F2-staging: Staged programming, partial evaluation, expression representations

**Cards.**

- [F2-staging-1](#F2-staging-1) One model with explicit static and dynamic inputs
- [F2-staging-2](#F2-staging-2) An explicit task graph with optional staged evaluation
- [F2-staging-3](#F2-staging-3) Equality saturation for offline model transformations
- [F2-staging-4](#F2-staging-4) Sampled winner regions before exact symbolic regions
- [F2-staging-5](#F2-staging-5) Certified shortlists using interval or affine evaluation
- [F2-staging-6](#F2-staging-6) Distill the selected candidate into a tree or region table
- [F2-staging-7](#F2-staging-7) Record binding branches before differentiating the model

#### F2-staging-1: One model with explicit static and dynamic inputs {#F2-staging-1}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, graph-compile, library-build, hardware-design, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-1) (historical text contains known errors).

**Proposal.** Express cost equations through an evaluation interface and choose
which inputs are fixed for each consumer. A library build may fix architecture
and configuration; an architecture experiment may leave hardware parameters
dynamic. Start with a manual split before attempting an automatic specializer.

**Evidence.** Carette, Kiselyov, and Shan's tagless-final work demonstrates multiple
interpreters, including partial evaluation, over one representation (JFP
19(5):509–543, 2009). AnyDSL supports conditional specialization through
partial-evaluation filters; its reported performance is mostly within 10% of its
references, with an approximately 20% outlier. Those are application results, not
cost-model evaluation results. Ordinary C++ template arguments do not implement
AnyDSL's “is this value known?” test.

**Conditions and limits.** Choosing binding times per field is a fine-grained
division, not automatically polyvariance. Polyvariance concerns multiple divisions
for a function or program point within a specialization. A separate specialization
per consumer can remain monovariant. DietCode's abstract confirms a shape-generic
space/model; the detailed micro-kernel/adaptation split comes from the earlier
evidence run, not that abstract. Treat it as a design analogy here.

**Experiment.** Profile selection first. Lift one model slice into a templated
interface, instantiate two binding-time divisions, and compare numerical results,
rankings, CPU cost, object size, and compile time. Retain runtime inputs wherever
the consumer cannot guarantee their values.

**Sources.** [Finally Tagless, Partially Evaluated](https://okmij.org/ftp/tagless-final/JFP.pdf),
[AnyDSL](https://compilers.cs.uni-saarland.de/papers/anydsl.pdf),
[Partial Evaluation and Automatic Program Generation](https://www.cs.utexas.edu/~novak/jonesgomardsestoft.pdf).

[Read this worked design as a separate page](design-walkthrough-staging-2026-10-03.html).

##### Worked design: Staged evaluation: prepare known values and share the formula {#staging-design-walkthrough .pilot-title}

**Worked design example · proposed alternative, not a production patch.**
A caller may evaluate many problems using the same hardware facts and kernel
configuration. A model developer may also want to see the expression that produced
a cost. These are related but different needs: reuse known work, and interpret
one formula in more than one way.

The meeting's **39:41** discussion separates when hardware, configuration, and
problem information become known. At **45:38**, Ryan describes cost equations
using multiplication, modulo, addition, and maxima. This example tests a small
part of that design space: prepare a few fixed values and evaluate one existing
phase formula numerically or with an expression trace.

It does not build a new model-authoring language, prove a faster binary, or
convert all of Origami to templates. It deliberately starts below that level.

###### 1. Separate when values are known from how formulas are represented {#staging-boundary .pilot-step}

There are two independent choices. A prepared value can hold reusable inputs
without using templates at all. Separately, a formula can delegate its arithmetic
operations to a numeric or explanatory evaluator. The diagram shows both; neither
requires generating machine code at runtime.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="staging-flow-title staging-flow-desc">
<title id="staging-flow-title">Prepare known values; evaluate one formula in two ways</title>
<desc id="staging-flow-desc">The current code evaluates a concrete numeric phase and caches intermediates per call. The proposal prepares known phase inputs and evaluates the same restricted formula numerically or with a concrete expression trace.</desc>
<defs><marker id="staging-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Prepare known values; evaluate one formula in two ways</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">One prediction request</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Per-call context</tspan><tspan x="260" dy="28.75">already caches intermediates</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Concrete double arithmetic</tspan><tspan x="260" dy="28.75">fixed control flow</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Scalar phase cost</tspan><tspan x="260" dy="28.75">no expression returned</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Another request</tspan><tspan x="260" dy="28.75">new evaluation context</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Inputs known for reuse</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Prepare fixed phase terms</tspan><tspan x="780" dy="28.75">keep shape terms dynamic</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">One phase formula</tspan><tspan x="780" dy="28.75">Numeric or Explain algebra</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Cost / expression trace</tspan><tspan x="780" dy="28.75">same arithmetic structure</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">More requests</tspan><tspan x="780" dy="28.75">reuse prepared values</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#staging-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Current code already avoids some repetition.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Preparation does not compile runtime types.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show evaluation flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>Current code already caches intermediate values inside a prediction
context. The proposal tests reuse across calls and a second interpretation of one
phase formula. It does not assume that every intermediate is independent of shape.</figcaption>
</figure>

###### 2. What is already explicit in the current code {#staging-current .pilot-step}

These excerpts come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
The compute cost for a matrix tile multiplies the number of matrix instructions
by the latency supplied by the hardware description:

`src/origami/gemm.cpp:919–931` — exact excerpt:

```cpp
size_t compute_mt_compute_latency(const problem_t& problem,
                                  const hardware_t& hardware,
                                  const config_t& config) {
  // Compute the number of matrix instructions
  size_t N_MI = compute_number_matrix_instructions(config.mt, config.mi);
  // Latency of a single MT_MxMT_NxMT_k tile is the latency of one MI multiplied by
  // number of MI per MT_MxMT_NxMT_k.
  size_t L_MI = hardware.get_mi_latency(config.mi.m, config.mi.n, config.mi.k, problem.mi_dtype);

  size_t L_MT = L_MI * N_MI;

  return L_MT;
}
```

Once configuration, instruction data type, and the relevant hardware facts are
fixed, this particular term can be prepared. That does not make the entire
prediction independent of problem shape. Today's `context_t` already computes
grid dimensions, launch parameters, traffic, and other intermediates once per
evaluation (`gemm.cpp:51–113`). We are not proposing to fix an absence of local
caching.

The second excerpt combines memory and compute costs for the steady-state
portion of the main loop. The prefetch setting `pgr` determines whether the
terms add or overlap; the latter is modeled with a maximum:

`src/origami/gemm.cpp:2233–2240` — exact excerpt:

```cpp
  const double L_mem_stream         = L_mem * static_cast<double>(num_main_iters);
  const double L_compute_stream     = L_compute * static_cast<double>(num_main_iters);
  const double L_compute_stream_eff = L_compute_stream * effective_tile_penalty;
  double L_main = (pgr <= 1)
      ? (L_mem_stream + L_compute_stream_eff)
      : std::max(L_mem_stream, L_compute_stream_eff);
  L_main *= eff_scale;
  L_main += L_cvt * static_cast<double>(num_main_iters) * effective_tile_penalty;
```

This is a real, bounded place to try another representation. The surrounding
function also models prologue, drain, terminal, tail, and other effects. Replacing
the whole model with this short expression would discard those costs.

Two limitations are visible here. The reusable numeric calculation is embedded
in per-call evaluation, and the formula directly produces a `double`. A separate
explanation function could describe it, but would duplicate the formula unless
both evaluations shared a source.

###### 3. Prepare only what the caller actually knows {#staging-prepare .pilot-step}

The proposed preparation step accepts already resolved instruction cost/count,
overlap mode, and conversion cost. These are example inputs, not a replacement
for Origami's hardware lookup or launch planning:

```cpp
struct FixedInputs {
    double instruction_cycles;
    std::size_t instruction_count;
    bool overlap;
    double conversion_cycles;
};

struct PreparedPhase {
    double compute_cycles;
    bool overlap;
    double conversion_cycles;
};

PreparedPhase prepare(FixedInputs fixed) {
    const double compute = fixed.instruction_cycles * static_cast<double>(fixed.instruction_count);
    if (!std::isfinite(compute) || compute < 0.0
        || !std::isfinite(fixed.conversion_cycles) || fixed.conversion_cycles < 0.0) {
        throw std::invalid_argument("invalid fixed phase costs");
    }
    return {compute, fixed.overlap, fixed.conversion_cycles};
}

struct DynamicInputs {
    double memory_cycles;
    std::size_t main_iterations;
    double tile_penalty;
    double efficiency_scale;
};
```

`PreparedPhase` is a value the caller owns. Preparation computes the fixed
compute term once; repeated evaluations can reuse that value. The example's
public structs illustrate the split, not a sealed production validation API.

Memory cost, iteration count, tile penalty, and efficiency scale remain dynamic.
Keeping those arguments explicit prevents a hardware-only preparation step from
silently freezing a shape-dependent term. A real adapter must establish the
dependencies before deciding what can move into preparation.

| Input or decision | When this example treats it as known | What can invalidate reuse |
| --- | --- | --- |
| Instruction count and latency | Preparation | Configuration, data type, hardware facts or calibration change |
| Overlap choice and conversion cost | Preparation | Model/backend schedule or coefficient changes |
| Memory cost, main iterations, penalty and scale | Evaluation | Problem shape and launch/model context |
| Numeric versus explanatory evaluator type | C++ compilation of its call site | A newly supported evaluator implementation |

This is not a complete cache design. A retained value needs an ownership/lifetime
policy; any shared cache also needs keys covering all relevant model and request
context. The earlier [plan discussion](design-walkthrough-plans-2026-10-03.html)
explains why recording a tile alone is insufficient.

###### 4. Write the phase formula once {#staging-formula .pilot-step}

The formula delegates constant construction, addition, multiplication, and maximum
to an `Algebra` object. Here “algebra” means that small set of operations, not
an assumption that floating-point rewrites obey all real-number identities:

```cpp
template<class Algebra>
auto evaluate(const PreparedPhase& fixed, DynamicInputs dynamic, Algebra algebra) {
    if (!std::isfinite(dynamic.memory_cycles) || dynamic.memory_cycles < 0.0
        || !std::isfinite(dynamic.tile_penalty) || dynamic.tile_penalty < 0.0
        || !std::isfinite(dynamic.efficiency_scale) || dynamic.efficiency_scale < 0.0) {
        throw std::invalid_argument("invalid dynamic phase inputs");
    }
    const auto iterations = algebra.constant(static_cast<double>(dynamic.main_iterations));
    const auto penalty = algebra.constant(dynamic.tile_penalty);
    const auto memory = algebra.multiply(algebra.constant(dynamic.memory_cycles), iterations);
    const auto compute = algebra.multiply(
        algebra.multiply(algebra.constant(fixed.compute_cycles), iterations), penalty);
    auto main = fixed.overlap ? algebra.maximum(memory, compute) : algebra.add(memory, compute);
    main = algebra.multiply(main, algebra.constant(dynamic.efficiency_scale));
    return algebra.add(main, algebra.multiply(
        algebra.multiply(algebra.constant(fixed.conversion_cycles), iterations), penalty));
}
```

The numeric interpretation is ordinary scalar arithmetic:

```cpp
struct Numeric {
    double constant(double value) const { return value; }
    double add(double left, double right) const { return left + right; }
    double multiply(double left, double right) const { return left * right; }
    double maximum(double left, double right) const { return std::max(left, right); }
};
```

The explanation interpretation performs the same operations while recording a
string expression. Its concrete value makes parity with numeric evaluation
testable:

```cpp
struct TraceValue {
    double value;
    std::string expression;
};

struct Explain {
    TraceValue constant(double value) const {
        std::ostringstream text;
        text << value;
        return {value, text.str()};
    }
    TraceValue add(TraceValue left, TraceValue right) const {
        return {left.value + right.value, "(" + left.expression + "+" + right.expression + ")"};
    }
    TraceValue multiply(TraceValue left, TraceValue right) const {
        return {left.value * right.value, "(" + left.expression + "*" + right.expression + ")"};
    }
    TraceValue maximum(TraceValue left, TraceValue right) const {
        return {std::max(left.value, right.value), "max(" + left.expression + "," + right.expression + ")"};
    }
};
```

The important reuse is the formula, not just a common function name. Adding the
explanation evaluator does not require copying the phase-composition code.
This follows Iglberger's emphasis on the intended separation: the operation's
interpretation can vary without requiring a public virtual hierarchy.

This explanation records the concrete branch chosen by `fixed.overlap`.
It is not a symbolic graph of every possible path. A graph-building or interval
evaluator would need explicit treatment of uncertain branches, valid domains,
rounding, and operations such as integer ceil/modulo. Derivatives of `max` at
ties are another separate obligation.

###### 5. A bounded experiment, not a full-model proof {#staging-result .pilot-step}

With invented inputs, compute costs 80 cycles per iteration, memory costs 100,
and four main iterations are evaluated. Overlap gives 400 phase cycles; adding
the two streams gives 720. Keeping the prepared compute term but changing memory
to 60 gives 320 under the overlapping model.

```text
overlap=400 serial=720 changed_memory=320
trace=((max((100*4),((80*4)*1))*1)+((0*4)*1))
parity_cases=432; numeric and explanation follow the same phase formula
```

The test checks 432 combinations of memory cost, compute cost, iteration count,
penalty, scale, overlap mode, and conversion cost. Both interpretations agree
exactly with a direct reference expression on that bounded grid, including zero
iterations. It also tests rejection of a negative dynamic input.

The reference follows the arithmetic order of the extracted steady-state formula,
using supplied terms. It does not invoke the full Origami model, validate those
terms against hardware, or prove equivalence over every floating-point input.
The trace is a debugging expression, not a serialization format or a sensitivity
analysis. Extremely large valid inputs can still overflow intermediate arithmetic;
a production result boundary must detect non-finite results.

What is established is modest and useful: one prepared input can serve changing
dynamic requests, and one phase formula serves numeric and explanatory evaluation.

###### 6. Where expression templates and specialization fit {#staging-templates .pilot-step}

The follow-on [input-binding walkthrough](design-walkthrough-binding-2026-10-03.html)
compares all eight compile/runtime combinations for three reduced input groups,
including runtime-prepared and cached-result baselines. It measures a small host
phase and traces why real dependencies cannot be inferred from record names.

This example does **not** need expression templates. It evaluates a small scalar
formula immediately, rather than retaining an expression's structure in nested
C++ types for later execution. It avoids copying that formula by supplying
operations, not by inventing a full language.

| Requirement | Candidate mechanism | What it does not imply |
| --- | --- | --- |
| Reuse known values across calls | Prepared value or callable with captured state | No new machine code or proven speedup |
| Numeric evaluation and a concrete trace | The small operation interface shown here | No arbitrary symbolic control flow |
| Fixed formula structure with useful compile-time rewrites or fused evaluation | Evaluate expression templates experimentally | No automatic win over ordinary optimized C++ |
| Formula structure supplied at runtime | An explicit graph/tape and interpreter or code generator | Ordinary templates cannot instantiate from runtime values |
| Avoid repeated runtime dispatch for known combinations | Instantiate concrete combinations at a factory/call site; consider type erasure outside | No guaranteed inlining through an erased call; possible code-size growth |

In this program, C++ instantiates `evaluate<Numeric>` and `evaluate<Explain>`
when compiling. `prepare` merely computes runtime data. Deferring preparation
until a graph compiler knows the problem does not instantiate new C++ types in
an already compiled host library. Creating new machine code then requires a
compiler or JIT, not an expression-template feature.

Preparation, specialization, and a model language can therefore be evaluated
separately. Measure preparation cost, number of reuses, selection latency,
compilation time, and object size before claiming a better CPU binary. Improving
a generated GPU kernel requires the kernel compiler to participate.

###### 7. Migration and next evidence {#staging-migration .pilot-step}

Keep the current concrete formula as the reference while experimenting with one
phase. Preserve arithmetic order and the source of every term; exercise both
overlap choices and boundary cases. Extend testing beyond the bounded grid to
representative model-generated terms before attempting integration.

Only after parity and useful diagnostics are demonstrated should a second phase
be considered. A whole-model port must also preserve shape-dependent ceil/modulo
counts, launch choices, tail behavior, validity checks, and candidate-set context.
An explanation interpreter must not silently become a different cost model.

The new capability is reuse of values and formula structure with explicit limits.
The evidence does not choose between a larger algebra interface, generated code,
a runtime expression tape, or leaving most of the existing model concrete.

###### 8. Reproduce the example {#staging-reproduce .pilot-step}

The complete C++17 program and reference checks are in
`archive/research-2026-10-03/walkthrough-staging/example.cpp`, with editable Excalidraw
and inline SVG diagrams in the same directory. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).


#### F2-staging-2: An explicit task graph with optional staged evaluation {#F2-staging-2}

*Underlying technique label from original run:* speculative | *Proposed uses:* library-build, graph-compile, runtime-selection, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-2) (historical text contains known errors).

**Proposal.** Represent dependencies, sequential costs, and overlapping branches
explicitly. Evaluate a runtime graph or specialize a fixed graph at build time.
Keep difficult cache/scheduling functions as named opaque leaves initially, and
make additional graph detail a deliberate model choice.

**Evidence.** Truffle, Terra, and Halide demonstrate different ways to stage and
compile programs. Terra's approximately 200-line figure covers the complete DGEMM
autotuner example; Halide's “up to 5×” result concerns pipelines written in a few
hours. Truffle's warmup and specialization costs also limit where staging helps.
None measures Origami. The saved max-plus evidence concerns specific self-timed
dataflow assumptions, not arbitrary resource-constrained GPU graphs.

**Conditions and limits.** A finer graph does not automatically predict better.
Specify task meaning, resource contention, numerical semantics, and whether a
lowering preserves predictions or intentionally changes the model. Opaque leaves
limit analysis. Runtime graph compilation may cost more than repeated interpretation;
compiled evaluators may be worthwhile only after reuse.

**Experiment.** Encode one attention pipeline and a small GEMM combining layer.
Compare direct C++, an interpreter, and generated straight-line code. Preserve
the original arithmetic order for an equivalence check, then separately evaluate
intentional model changes. Record graph construction, compilation, and evaluation
time rather than reporting only steady-state execution.

**Sources.** [Truffle partial evaluation](https://chrisseaton.com/rubytruffle/pldi17-truffle/pldi17-truffle.pdf),
[Terra](https://cs.stanford.edu/~zdevito/pldi071-devito.pdf),
[Halide](https://people.csail.mit.edu/jrk/halide-pldi13.pdf).

#### F2-staging-3: Equality saturation for offline model transformations {#F2-staging-3}

*Underlying technique label from original run:* speculative | *Proposed uses:* offline-development, regression-testing, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-3) (historical text contains known errors).

**Proposal.** Lift a small cost-expression language into an e-graph. Apply sound
rewrite rules to simplify fixed-input regions, compare model versions, or extract
readable expressions. Keep fidelity changes outside equivalence rewriting.

**Evidence.** egg, Tensat, and Ruler demonstrate equality-saturation techniques in
other domains. In the reported TASO-equality verification task, egg took 1.56 s,
or 0.52 s with batching, versus Z3's 24.65 s. That comparison is not a generic
solver speedup. The cited treewidth extraction work addresses summed DAG costs
with shared nodes counted once; it does not directly implement arbitrary
readability objectives. Herbie is a floating-point rewriting reference, not
evidence that real-number identities preserve C++ floating-point behavior.

**Conditions and limits.** If two roots merge under sound rules, that supports
equivalence within the specified semantics. Failure to merge does not prove a
difference: time limits, scheduler choices, opaque leaves, and incomplete rules
can prevent it. Localizing changes from unmerged nodes is an exploratory heuristic.
Distinguish real arithmetic, checked integers, and floating-point rounding; handle
overflow, invalid values, and candidate-set inputs explicitly.

**Experiment.** Use only the top-level combining layer and a small validated rule
set. Measure simplification, extraction time, and numerical agreement. Introduce
known equivalent and non-equivalent edits to test whether the tool explains them,
reporting inconclusive cases rather than labeling them differences.

**Sources.** [egg](https://arxiv.org/abs/2004.03082),
[Tensat](https://arxiv.org/abs/2101.01332),
[DAG extraction](https://cse.hkust.edu.hk/~parreaux/publication/oopsla24a/),
[Herbie](https://doi.org/10.1145/2813885.2737959).

#### F2-staging-4: Sampled winner regions before exact symbolic regions {#F2-staging-4}

*Underlying technique label from original run:* speculative | *Proposed uses:* library-build, graph-compile, runtime-selection, regression-testing, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-4) (historical text contains known errors).

**Proposal.** Sample which candidate wins across shape space, measure boundary
fragmentation, and reduce the candidate set at an explicit tolerated cost increase.
Use exact symbolic subregions only where the cost expressions support them.

**Evidence.** Plan diagrams provide this representation in query optimization.
Origami's tile/wave counts use integer quotients, but its complete cost includes
ratios, products, branches, and min/max. Fixing quotient residues does not turn
nonlinear inequalities into Presburger arithmetic. The L2 squared-headroom boost
and the L1 `clamp01` path are different expressions. In Reddy and Haritsa's paper,
the Q8 counts of 68 and 31 refer to separate examples, not one diagram.

**Conditions and limits.** Even within a residue class, rational expressions and
max/min boundaries need additional analysis. Polynomial bounds over polytopes do
not directly certify arbitrary rational functions or clamps. Sampled coverage
does not prove coverage between samples. Reduced diagrams can approximately
satisfy assumptions that fail for full diagrams, so failed exact analysis need not
end the exploration. Freeze the candidate-set context when interpreting regions.

**Experiment.** Sample a logarithmic grid plus tile-boundary neighbours on one
architecture. Record distinct winners, connected regions, and reduction curves.
Test reduced sets on withheld boundary points. Attempt exact analysis only for
small subexpressions and state the certified domain separately from sampled results.

**Sources.** [Plan diagrams](https://www.vldb.org/archives/website/2005/program/paper/fri/p1228-reddy.pdf),
[barvinok](https://barvinok.sourceforge.io/barvinok.pdf),
[Robust plan reduction](http://www.vldb.org/pvldb/vol1/1453976.pdf).

#### F2-staging-5: Certified shortlists using interval or affine evaluation {#F2-staging-5}

*Underlying technique label from original run:* speculative | *Proposed uses:* regression-testing, offline-development, library-build, hardware-design

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-5) (historical text contains known errors).

**Proposal.** Bound differences between candidate costs over a specified input
box. Sharing uncertainty symbols can retain dependencies; a sign-definite
enclosure can prove dominance with respect to the model. Otherwise subdivide or
return “unknown” and retain the candidate.

**Evidence.** Interval and affine arithmetic supply enclosure techniques.
Plan-diagram reduction supplies a selection analogy. The original robust-plans
URL ended in `1453955.pdf` and identified a different paper; the correct lead is
`1453976.pdf`. The saved 2005 plan-diagram check reports that plans covering 80%
of space averaged about 16–23% of plan cardinality across optimizers, and an
actual average cost increase below 2% at a 10% threshold. The affine-arithmetic
timing figures from a dead URL remain unverified and are not used here.

**Conditions and limits.** Fixing ceil/floor quotients does not remove max/min kinks
or branch changes. Split on those outcomes or use sound abstract handling.
Shared inputs do not guarantee exact cancellation of nonlinear dependencies.
Outward rounding, division near zero, integer overflow, policy rejection, and
opaque functions need defined enclosure semantics. A proof about predicted costs
does not certify measured GPU performance.

**Experiment.** First measure how much a coefficient edit changes sampled winners.
Then implement a small trusted enclosure layer for one cost slice, validate it
against concrete evaluations, and report certified, disproved, and inconclusive
candidate pairs. Keep fallback for uncertified regions; do not call sampling a proof.

**Sources.** [Affine arithmetic lead](https://www.ic.unicamp.br/~stolfi/EXPORT/projects/affine-arith/Doc/aa.pdf)
(URL unavailable in the saved check),
[Plan diagrams](https://www.vldb.org/conf/2005/papers/p1228-reddy.pdf),
[Robust plan reduction](http://www.vldb.org/pvldb/vol1/1453976.pdf).

#### F2-staging-6: Distill the selected candidate into a tree or region table {#F2-staging-6}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, graph-compile, library-build, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-6) (historical text contains known errors).

**Proposal.** For fixed model, profile, runtime options, and candidate-set context,
label sampled problems with Origami's selected candidate. Fit a small classifier
or table and fall back to the model where the distilled selector is unsupported.
Use the same representation to inspect changes between model versions.

**Evidence.** Model compression supplies the teacher/student idea. MLKAPS fits
separate trees per design parameter to surrogate-optimized configurations; it is
not a single candidate-ID classifier. Its quoted concern about unacceptable
regressions concerns dgeqrf, while its dgetrf discussion is different. Seer's
reported 6.5× geomean compares individual kernel variants, not one best fixed
baseline; its CGO venue was not confirmed in the saved check. It is AMD Research
prior art, not evidence that the authors belong to Origami's team.

**Conditions and limits.** Predict a valid candidate ID to avoid synthesizing an
unavailable combination from separate parameter predictions. Matching the teacher
preserves its mistakes. A sampled tree comparison localizes sampled disagreements,
not every possible model change. A 16-point-per-axis grid has 4,096 cells in three
dimensions and 65,536 with batch; finer grids require their own budget justification.

**Experiment.** Compare shallow trees, compressed tables, and direct evaluation on
held-out shapes and boundaries. Report teacher agreement, GPU regret where
measurements exist, fallback rate, size, and end-to-end CPU time. Derive thresholds
for fallback from measured errors rather than assuming derived features suffice.

**Sources.** [Seer](https://arxiv.org/html/2403.17017v1),
[MLKAPS](https://arxiv.org/abs/2501.05811),
[Model compression](https://www.cs.cornell.edu/~caruana/compression.kdd06.pdf).

#### F2-staging-7: Record binding branches before differentiating the model {#F2-staging-7}

*Underlying technique label from original run:* speculative | *Proposed uses:* offline-development, hardware-design, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F2-staging-7) (historical text contains known errors).

**Proposal.** Instrument semantically named max/min decisions to record the
winner, alternatives, and margins. Add local derivatives only for continuous
inputs where they answer a specific question, such as bandwidth sensitivity.

**Evidence.** Automatic differentiation and abs-normal forms provide relevant
machinery for piecewise-smooth functions. They do not make derivatives meaningful
for discrete tile changes. The local code has 102 lines containing `std::max`
and 107 call occurrences; those are different counts. Not every call represents
a physical bottleneck—some are guards or clamps.

**Conditions and limits.** The proposed distance-to-switch estimate
`abs(branch_difference) / abs(local_derivative)` is a first-order heuristic valid
only while its local branch assumptions hold. At a tie, report directional or
nonsmooth behavior rather than one universal derivative. Reverse-mode operation
count bounds do not eliminate tape/memory cost. A source search that found no GPU
application is not proof none exists.

**Experiment.** Name a small number of actual resource-composition sites and
record witnesses without changing evaluation. Compare model revisions and
measured regressions using those witnesses. For a few hardware parameters,
compare derivatives with finite differences on both sides of boundaries, and
report instrumentation overhead and ambiguous physical interpretations.

**Sources.** [Enzyme](https://arxiv.org/abs/2010.01709),
[Abs-normal forms](https://doi.org/10.1080/10556788.2013.796683),
[Evaluating Derivatives](https://epubs.siam.org/doi/book/10.1137/1.9780898717761).

### F3-criticalpath: Critical-path and resource-contention models, adaptive fidelity

**Cards.**

- [F3-criticalpath-1](#F3-criticalpath-1) A hierarchy of named resource bounds
- [F3-criticalpath-2](#F3-criticalpath-2) Contention-aware memory costs with a fixed-point solve
- [F3-criticalpath-3](#F3-criticalpath-3) Timed event graphs and scheduling bounds for the K loop
- [F3-criticalpath-4](#F3-criticalpath-4) Statistical critical paths with shared uncertainty sources
- [F3-criticalpath-5](#F3-criticalpath-5) Hardware what-ifs with fixed and reselected configurations
- [F3-criticalpath-6](#F3-criticalpath-6) Comparable costs and data movement for fused regions
- [F3-criticalpath-7](#F3-criticalpath-7) Escalate model detail when the decision is uncertain

#### F3-criticalpath-1: A hierarchy of named resource bounds {#F3-criticalpath-1}

*Underlying technique label from original run:* established | *Proposed uses:* runtime-selection, hardware-design, regression-testing, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-1) (historical text contains known errors).

**Proposal.** Return component costs, the limiting modeled resource, and the margin
to alternatives at several levels: grid, workgroup, and loop iteration. Encode
which costs overlap and which serialize as explicit model rules.

**Evidence.** Roofline-style models, ECM, OSACA, and Facile provide precedents for
resource-based explanations. Facile's IISWC 2023 abstract claims state-of-the-art
accuracy and almost two orders of magnitude faster evaluation than existing
models. The saved evidence does not establish that it is less accurate than uiCA.
ECM's detailed architecture/overlap claims come from the earlier evidence run;
the fetched abstract alone does not establish every processor-specific detail.

**Conditions and limits.** A maximum over independently estimated bounds need not
equal realized execution time. Overlap and shared-resource assumptions are part
of the model, and must be tested. Distinguish a near-tie between bounds from an
uncertainty estimate. Interpretation should follow the equations actually used,
including guards and conversion costs, rather than attaching resource names to
every `max` mechanically.

**Experiment.** Expose existing components without changing the score. Ask whether
the reported bottlenecks explain known performance changes, then compare those
explanations with counters or controlled hardware/configuration perturbations.
Measure how often different levels disagree and whether the disagreement reveals
missing detail or incorrect component estimates.

**Sources.** [Facile](https://arxiv.org/abs/2310.13212),
[ECM](https://arxiv.org/abs/1410.5010), [OSACA](https://github.com/RRZE-HPC/OSACA).

#### F3-criticalpath-2: Contention-aware memory costs with a fixed-point solve {#F3-criticalpath-2}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, offline-development, hardware-design, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-2) (historical text contains known errors).

**Proposal.** Couple memory duration to concurrency and offered load. Use a
Little's-law-style capacity limit and a load-dependent latency model, then solve
for an execution time consistent with the load it induces. This is an alternative
to assuming bandwidth scales linearly with each hardware parameter.

**Evidence.** GPU architecture models and Volkov's latency-hiding work motivate
the interaction between concurrency, memory, and execution. Volkov's abstract
reports prior-model throughput errors up to 1.7×, but the saved check does not
establish their direction or every named baseline. AMALI adds tensor-core,
microbenchmarked constant/instruction-cache launch-latency, and multi-warp
modeling; the original attribution solely to tensor cores was incomplete.
These studies do not validate this fixed-point construction for AMD GEMM ranking.

**Conditions and limits.** The proposed scalar equation can have a unique root
if its duration response is non-increasing and continuous over a valid bracket;
those conditions must be checked for the chosen formulas. They do not guarantee
convergence of naive fixed-point iteration. Discontinuities, multiple resources,
and changing workgroup schedules can invalidate the argument. Use a bracketed
solver where its assumptions hold and report failure explicitly.

**Experiment.** Start with one memory-bound model slice and controlled concurrency
changes. Compare constant-bandwidth, concurrency-capped, and coupled models using
held-out latency and selection regret. Record solve cost, bracket failures, and
whether added parameters can be identified from the measurements.

**Sources.** [Volkov thesis](https://www2.eecs.berkeley.edu/Pubs/TechRpts/2016/EECS-2016-143.html).
The original-card audit retains the GPUMech, MDM, and AMALI source checks and their
scope limitations; no new hardware ranking results are asserted here.

#### F3-criticalpath-3: Timed event graphs and scheduling bounds for the K loop {#F3-criticalpath-3}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, library-build, graph-compile, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-3) (historical text contains known errors).

**Proposal.** Represent loads, LDS traffic, matrix instructions, and dependencies
as a timed event graph. Buffer tokens model permitted overlap. For a fully
specified graph satisfying the analysis assumptions, compute its maximum cycle
ratio as a steady-state period, then account for startup, drain, and tail work.
Adding resource circuits is part of this proposed model construction.

**Evidence.** Rau defines the minimum initiation interval
`MII = max(RecMII, ResMII)` as a lower bound: an achievable schedule can require
more cycles. His Cydra 5 experiments achieved MII for 96% of 1,327 loops; the
execution-time statistics cover 597 executed loops. This does not establish that
MII equals a GEMM loop's period. De Groote and colleagues assume fixed durations
and unlimited auto-concurrency; their transformed linear constraint graph admits
maximum-cycle-ratio analysis. They do not prescribe the resource-circuit
construction claimed in the original card.

**Conditions and limits.** Keep three quantities distinct: the scheduling lower
bound, the exact period of the specified abstract graph, and the kernel's actual
period. Finite loops need transient analysis. Hardware/configuration knowledge
does not make actor costs problem-independent when contention or edge tiles
depend on M/N/K. Resource scheduling choices can create additional cycles and
constraints; a graph with missing constraints can be optimistically wrong.

**Experiment.** Model one known schedule with a few actors. Compare its analytical
cycle ratio with a small event simulation of that same graph, including short
loops, before comparing with GPU timings. Record the gap above MII and attribute
it to represented or missing constraints. Treat the graph as an optional predictor,
not an automatically more accurate stage.

**Sources.** [Iterative Modulo Scheduling](https://shiftleft.com/mirrors/www.hpl.hp.com/techreports/94/HPL-94-115.pdf),
[Max-plus dataflow analysis](https://ris.utwente.nl/ws/files/5444242/Groote12max.pdf).

#### F3-criticalpath-4: Statistical critical paths with shared uncertainty sources {#F3-criticalpath-4}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-4) (historical text contains known errors).

**Proposal.** Represent uncertain costs as first-order canonical forms with shared
sources across candidates. Propagate sums and approximate maxima, then estimate
which candidate or resource wins under the assumed uncertainty distribution.

**Evidence.** Statistical static timing analysis provides canonical forms and
moment-matched maxima. The saved DAC 2004 study concerns circuit timing, not
GPU ranking. After a maximum, the real distribution is generally not Gaussian;
later Gaussian calculations concern its approximation. Reducing several inputs
pairwise can depend on reduction order.

**Conditions and limits.** With unit-variance sources, each coefficient already
contains one standard deviation; use `abs(a_i - b_i)` for sensitivity differences
without multiplying by another sigma. If inputs retain physical units, include
their covariance explicitly. Shared global terms cancel only where sensitivities
match. Residual independence must not be assumed for a subexpression shared by
two candidates. Handle zero difference variance deterministically. Modeling
uncertain coefficients does not by itself solve sensitivity over coupled design
variables.

**Experiment.** Choose a few explicit shared sources, compare approximate win
probabilities with Monte Carlo, and stress exact and near ties. Repeat different
max-reduction orders, retain shared residual identities, and compare against
measured model errors before interpreting the probabilities as confidence about
hardware performance. Report computation cost alongside calibration error.

**Sources.** [DAC statistical timing paper](https://people.eecs.berkeley.edu/~alanmi/research/timing/papers/sta_ibm.pdf),
[Clark's maximum-of-normal-variables paper](https://pubsonline.informs.org/doi/10.1287/opre.9.2.145)
(formula details were not independently re-read in the saved check).

#### F3-criticalpath-5: Hardware what-ifs with fixed and reselected configurations {#F3-criticalpath-5}

*Underlying technique label from original run:* emerging | *Proposed uses:* hardware-design, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-5) (historical text contains known errors).

**Proposal.** Perturb a hardware parameter and report two answers: how a fixed
candidate changes and what happens after selecting again. Add graph changes only
when a scalar parameter cannot express the hypothetical architecture.

**Evidence.** Habitat illustrates that deployed cross-device behavior includes
kernel selection changes. Its 18.0% MLP and 29.8% wave-scaling errors are averages
over their respective operation subsets, not complete-system “alone” ablations.
The results do not invalidate fixed-kernel what-ifs; those answer a different
question. Daydream includes Schedule as well as selection, insertion/removal, and
scaling transformations. Its distributed prediction results have exceptions at
20 and 40 Gbps.

**Conditions and limits.** Hypothetical hardware may leave the model's calibrated
domain. Re-selection over today's candidates cannot predict kernels that would
be written for a new architecture. Structural changes to cache topology, scheduling,
or supported instructions need more than edited constants. A fixed-candidate
counterfactual is meaningful when its schedule and feasibility remain defined.

**Experiment.** Use existing hardware pairs or controlled parameter changes to
compare fixed-candidate and reselected predictions. Identify when an apparent
prediction error is actually a change of chosen algorithm. Only then attempt
architecture changes that require graph surgery, with assumptions displayed in
the result.

**Sources.** Habitat and Daydream publication details and checked result contexts
are retained in this card's original-source audit. Timeloop's energy role remains
a research lead rather than verified support for an Origami energy model.

[Read this worked design as a separate page](design-walkthrough-plans-2026-10-03.html).

##### Worked design: Plan identity: separate choosing settings from evaluating them {#plans-design-walkthrough .pilot-title}

**Worked design example · proposed alternative, not a production patch.**
A developer comparing two kernel configurations needs each reported cost to
refer to the settings being compared. A caller asking Origami to *choose*
settings has a different need. Combining those requests can make an apparently
fixed candidate change meaning during prediction.

At **28:24** in the October 2 meeting, Ryan discussed backend-specific schedules
and hardware “what-if” analysis. To vary a setting and interpret the result, we
need to know whether evaluation honored that setting or chose another internally.

Workgroup mapping (WGM) provides a concrete example. It determines how groups of
GPU threads are assigned over output tiles, or blocks of matrix work. The current
analytical GEMM path predicts a mapping of its own. This discussion separates
fixed evaluation from automatic planning without claiming today's automatic
choice is wrong.

###### 1. Two questions deserve different requests {#plans-boundary .pilot-step}

“What does this exact mapping cost?” and “Choose a mapping and estimate its cost”
can share an evaluator, but not an ambiguous input convention. The proposed
planner produces a resolved plan: a value recording the choices evaluation will
consume. A fixed request bypasses the planner's choice.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="plans-flow-title plans-flow-desc">
<title id="plans-flow-title">Choose a plan explicitly before predicting its cost</title>
<desc id="plans-flow-desc">GEMM estimation predicts its own workgroup mapping. The proposed fixed and automatic request paths produce an explicit plan that evaluation reads without replanning.</desc>
<defs><marker id="plans-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Choose a plan explicitly before predicting its cost</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller supplies a mapping</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">GEMM estimation context</tspan><tspan x="260" dy="28.75">predicts its own mapping</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Analytical model evaluates</tspan><tspan x="260" dy="28.75">context-selected mapping</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Result keeps config_t</tspan><tspan x="260" dy="28.75">including requested fields</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Fixed versus automatic intent</tspan><tspan x="260" dy="28.75">not explicit in this call</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Fixed or automatic request</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Honor a fixed mapping</tspan><tspan x="780" dy="28.75">or call a planner once</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">ResolvedPlan</tspan><tspan x="780" dy="28.75">records the chosen mapping</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Prediction reads the plan</tspan><tspan x="780" dy="28.75">no planner argument</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Plan identity + cost</tspan><tspan x="780" dy="28.75">refer to the same settings</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#plans-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">This left path is estimation, not simulation.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">The example supports three mapping values.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show evaluation flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>The left column is specifically GEMM estimation. Formocast simulation
already consumes the supplied mapping. The proposal separates choosing settings
from evaluating settings; it does not supply a new mapping heuristic.</figcaption>
</figure>

###### 2. The supplied and evaluated settings differ today {#plans-current .pilot-step}

These excerpts come from `413bdefb94ab43c65c944a345c7fdae123f53827`.
The estimation context assigns its mapping from a prediction function:

`src/origami/gemm.cpp:108–110` — exact excerpt:

```cpp

  // Workgroup mapping
  wgm = predict_workgroup_mapping(problem, hardware, config, grid_m, grid_n, splitting_factor);
```

`predict_workgroup_mapping` (`gemm.cpp:260`) derives a mapping without reading
`config.workgroup_mapping`. Downstream code reads `context.wgm`
(`gemm.cpp:1144`). Changing only the supplied WGM field therefore does not change
that analytical mapping. The returned result contains a copy of the input
configuration (`origami.cpp:702–707`), not a record of every internal model choice.

Contrast that with the Formocast wrapper, which assigns the supplied mapping
to simulator input:

`src/origami/gemm.cpp:2765–2769` — exact excerpt:

```cpp
  size_mapping.workGroupMapping         = config.workgroup_mapping;
  size_mapping.workGroupMappingXCC      = tparams(config).workgroup_mapping_xcc;
  size_mapping.workGroupMappingXCCGroup = tparams(config).workgroup_mapping_xcc_group;
  size_mapping.globalSplitUCoalesced    = tparams(config).global_split_u_coalesced;
  size_mapping.globalSplitUWorkGroupMappingRoundRobin =
```

The simulator reads it at `formocast_simulator.cpp:521`. The distinction is not
“Origami ignores mapping”; these two modes obtain their mapping differently.
A fixed-plan interface would expose that difference without making callers read
each backend to discover it.

The [saved WGM evidence](origami-research-2026-10-03.html#measured-gemm-estimation-ignores-candidate-wgm-simulation-consumes-it)
reports 5,250,200 WGM-only candidate groups with identical estimation costs for
f16 using gfx942/gfx950 descriptions. Those are saved CPU model evaluations,
not GPU timings; no new sweep is claimed here. They illustrate why repeating
WGM variants need not add distinct analytical information to a ranking.

###### 3. Resolve the request before evaluating it {#plans-alternative .pilot-step}

Fixed and automatic requests have different types. The fixed request carries
the mapping to honor; the automatic request asks a planner to supply one:

```cpp
struct Tile {
    std::size_t rows;
    std::size_t columns;
    std::size_t depth;
};

struct FixedRequest {
    Tile tile;
    int mapping;
};

struct AutomaticRequest {
    Tile tile;
};
```

The resolved value holds the tile and mapping privately and has no field setters.
It can be copied or replaced as a value, but prediction cannot quietly edit its
mapping. This small domain supports mappings 1, 4, and 8:

```cpp
class ResolvedPlan {
public:
    static ResolvedPlan fixed(FixedRequest request) {
        if (request.tile.rows == 0 || request.tile.columns == 0 || request.tile.depth == 0) {
            throw std::invalid_argument("zero tile dimension");
        }
        if (request.mapping != 1 && request.mapping != 4 && request.mapping != 8) {
            throw std::invalid_argument("mapping outside this example's domain");
        }
        return ResolvedPlan(request.tile, request.mapping);
    }

    int mapping() const { return mapping_; }

    auto execution_key() const {
        return std::make_tuple(tile_.rows, tile_.columns, tile_.depth, mapping_);
    }

private:
    ResolvedPlan(Tile tile, int mapping) : tile_(tile), mapping_(mapping) {}
    Tile tile_;
    int mapping_;
};
```

Real Origami also has negative mappings and more launch parameters. Rejecting
those values here is an example limitation, not a proposed library rule.
A production plan must represent all relevant supported settings, including
splitting, backend parameters, and other mapping dimensions.

Automatic preparation calls a supplied planner once, then uses the same validation
as a fixed request:

```cpp
template<class ChooseMapping>
ResolvedPlan prepare(AutomaticRequest request, ChooseMapping choose_mapping) {
    return ResolvedPlan::fixed({request.tile, choose_mapping(request.tile)});
}
```

The planner is a Strategy in Iglberger's sense: it varies how the requested choice
is made. The resulting plan is data, not a Command merely because it will be used
later. Recording a choice does not require inheritance or expression templates.

###### 4. Evaluation and identity refer to the resolved choice {#plans-evaluation .pilot-step}

The test evaluator has no planner argument. It looks up invented costs for three
exact plans, using every field represented in this small example:

```cpp
double fixture_prediction(const ResolvedPlan& plan) {
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 1)) return 120.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 4)) return 110.0;
    if (plan.execution_key() == std::make_tuple(std::size_t{128}, std::size_t{128},
                                               std::size_t{64}, 8)) return 100.0;
    throw std::invalid_argument("plan absent from fixture");
}
```

This table is not an analytical model and does not show that mapping 8 is faster
on a GPU. Its purpose is to make loss of the mapping observable: two fixed requests
must reach different entries, and repeated evaluation of an automatic plan must
not invoke the planner again.

`execution_key()` includes mapping, so plans are not merged simply because their
tile dimensions match. It omits *how* the settings were selected: fixed and
automatic requests resolving to the same settings describe the same execution
within this domain.

This is **not a complete prediction-cache key**. Reuse also depends on the
problem, hardware/profile and model version, relevant candidate-set context,
and all execution parameters that affect the result. Execution identity,
prediction reuse, and “same tile for a tie-break” are different equivalence rules.

###### 5. What the executable demonstrates {#plans-result .pilot-step}

```text
fixed: mapping=1 cost=120; mapping=8 cost=100
automatic: mapping=4 cost=110 planning_calls=1
plan identity retains mapping; unsupported fixture inputs are rejected
```

Fixed requests retain mappings 1 and 8, and their keys differ. The automatic
request records mapping 4; two evaluations leave the planning-call count at one.
Assertions also check equivalent fixed plans, zero tile dimensions, unsupported
mappings, and absent fixture entries.

This demonstrates a reproducible input to evaluation, not better prediction
accuracy. A real fixed-plan evaluator must consume mapping in its equations.
Storing a `ResolvedPlan` while still calling today's internal mapping-selection
function would leave the original issue intact.

###### 6. A compatible path and unresolved choices {#plans-migration .pilot-step}

Keep automatic estimation under its existing behavior. Introduce a fixed-plan
experiment beside it, and have backend adapters declare which mode they support.
An unsupported fixed-plan request must not silently use automatic settings.

Before moving a caller, compare returned settings with those consumed by the
analytical and simulation paths. Test defaults, signed mappings, splitting,
backend conversions, and candidate identity. Check the actual launch too: a model
plan does not prove an executable backend implements those settings. Estimation
and simulation costs also need a units audit before comparison.

Automatic planning can depend on problem shape. If shape is unknown, the result
cannot yet be a fully fixed launch plan. Retain unresolved choices explicitly or
delay preparation; do not freeze shape-dependent mapping because hardware and
tile dimensions are already known.

The practical gain is an answer to “what did we evaluate?” The next discussion
asks [which work can be prepared once and which must remain dynamic](design-walkthrough-staging-2026-10-03.html).

###### 7. Reproduce the example {#plans-reproduce .pilot-step}

The complete C++17 source and assertions are in
`archive/research-2026-10-03/walkthrough-plans/example.cpp`, alongside editable Excalidraw
and inline SVG diagrams. From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).


#### F3-criticalpath-6: Comparable costs and data movement for fused regions {#F3-criticalpath-6}

*Underlying technique label from original run:* speculative | *Proposed uses:* graph-compile, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-6) (historical text contains known errors).

**Proposal.** Before modeling arbitrary fusion, establish that costs compose
across kernels and shapes. Compare fused and unfused work on one coherent scale,
then introduce tile-level dependencies, data reuse, and resource limits.

**Evidence.** XLA's fusion discussion says priority fusion can work by comparing
modeled costs without actual time estimates. Cross-kernel additivity and
comparability are needed; absolute time calibration is not necessary for every
fusion decision. A shared scale becomes necessary when comparing independent
models or code-generation backends. The saved Mirage, LoopTree, and MPK research
offers fusion/data-movement mechanisms; none validates Origami's current score
as an additive fused-region cost.

**Conditions and limits.** Ordinal within-set rankings do not define a sum of
kernel costs. Candidate-set-dependent scores need explicit context. Parallel
execution and communication overlap cannot be modeled by summing latencies alone.
Traffic lower bounds constrain feasibility but do not determine an attainable
schedule. Current estimation cycles and Formocast microseconds also need an
explicit conversion or separate interpretation.

**Experiment.** Start with one two-operation fusion and a measured unfused
baseline. Audit traffic and cross-shape score consistency, then compare additive,
overlap-aware, and tile-graph predictions. Record when register pressure,
synchronization, or schedule changes erase the expected reuse benefit. Keep a
relative-model comparison separate from calibrated time prediction.

**Sources.** [XLA GPU cost-model discussion](https://github.com/openxla/xla/discussions/10065).
The original audit preserves the fusion papers, verified benchmark contexts, and
unverified Orojenesis DOI/license lead.

#### F3-criticalpath-7: Escalate model detail when the decision is uncertain {#F3-criticalpath-7}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, graph-compile, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F3-criticalpath-7) (historical text contains known errors).

**Proposal.** Attach empirically calibrated error bands to cheap estimates and
spend additional work on candidates that might alter the selection. Explore
component-bound features and learned corrections as alternatives to a uniformly
detailed model.

**Evidence.** Concorde combines per-resource analysis with a learned model for
CPU simulation. It reports 2.51% of test samples exceeding 10% error and roughly
five orders of magnitude speedup for million-instruction regions, excluding the
one-time analytical cost. This is not a GPU-selection speedup. Its text says IPC
frequently deviates from the exact minimum bound, motivating combination rather
than treating independent bounds as an exact result.

**Conditions and limits.** Empirical bands are not sound enclosures. Pairwise
overlap with the current leader is not the only escalation case: a candidate
whose interval lies entirely below the leader also threatens it. Multiple
candidates and adaptive decisions need joint or selection-aware validation.
Recalibrate on architecture, workload, and candidate-set changes. SMARTS and PKA
details not verified in the saved run remain leads.

**Experiment.** Compare a uniform cheap model, a uniform detailed model, and an
adaptive cascade on held-out shapes. Escalate candidates whose plausible cost can
beat the incumbent under the chosen interval rule. Measure missed winners,
regret, total evaluation cost, and realized coverage after adaptive selection.

**Sources.** The original audit records the Concorde source and checked numerical
context, plus the separately labeled SMARTS, PKA, and multifidelity leads.

### F4-uq: Uncertainty quantification, sensitivity, active learning, risk-aware selection

**Cards.**

- [F4-uq-1](#F4-uq-1) Describe sensitivity over feasible candidate sets
- [F4-uq-2](#F4-uq-2) Win probabilities with explicit covariance assumptions
- [F4-uq-3](#F4-uq-3) Calibrate shortlist risk rather than assuming a near-best band is confidence
- [F4-uq-4](#F4-uq-4) Allocate measurements using a calibrated model prior
- [F4-uq-5](#F4-uq-5) Compare model fidelities before building a ladder
- [F4-uq-6](#F4-uq-6) Tail-risk change gates and diverse shortlists
- [F4-uq-7](#F4-uq-7) Sample boundaries and regimes for regression coverage

#### F4-uq-1: Describe sensitivity over feasible candidate sets {#F4-uq-1}

*Underlying technique label from original run:* emerging | *Proposed uses:* offline-development, hardware-design, regression-testing, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-1) (historical text contains known errors).

**Proposal.** Group coupled configuration choices and compute a conditional-variance
Shapley decomposition over an explicitly weighted feasible candidate list. Use a
separate uncertainty analysis for genuinely uncertain hardware/model inputs.

**Evidence.** Song, Nelson, and Staum show Shapley effects summing to total output
variance for dependent as well as independent inputs. Hutter's fANOVA uses
random-forest marginals over a product configuration space; it is not the same
operation as conditional group-by calculations over a constrained candidate list.
Its 87% single-hyperparameter example and 88% total-main-effects table entry are
different quantities. Expensive pairwise timings cited in the original card
concern CLASP-Riposte, not every scenario.

**Conditions and limits.** Candidate-list importance is a descriptive landscape
analysis under chosen weights, not automatically uncertainty quantification or
causal importance. Duplicating configurations or conditioning down to singleton
cells can change the attribution. Compare global and near-best regions, since
parameters explaining poor candidates may not distinguish good ones. Standard
Sobol analysis requires its independence assumptions or an appropriate extension.

**Experiment.** Deduplicate meaningful configuration identities, state the
weighting, and calculate grouped importance on the full and near-best sets.
Perturb list composition and weights to expose instability. Compare conditional
Shapley with simpler grouped perturbations before investing in a general engine.

**Sources.** [Shapley effects](https://doi.org/10.1137/15M1048070).
The original audit preserves Hutter's fANOVA results and the unverified EVPPI and
grouped-factor leads.

#### F4-uq-2: Win probabilities with explicit covariance assumptions {#F4-uq-2}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, regression-testing, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-2) (historical text contains known errors).

**Proposal.** Use canonical statistical forms to approximate pairwise cost
differences, identify uncertain bottlenecks, and prioritize calibration. Share
uncertainty sources across candidates instead of treating their errors independently.

**Evidence.** The journal statistical-timing paper is Visweswariah and eight
coauthors, IEEE TCAD 25(10):2170–2180 (2006), extending the five-author DAC work.
Clark's 1961 citation was confirmed by metadata in the saved check; that did not
revalidate every formula. These are circuit-timing precedents, not measured
Origami ranking guarantees.

**Conditions and limits.** An additive source cancels from a cost difference when
the candidates have equal sensitivities. A positive common multiplicative factor
preserves exact ordering but generally does not cancel from a linearized variance.
For example, costs `bytes_A / BW` and `bytes_B / BW` retain their order for positive
BW, while a Gaussian linearization can invent a small flip probability. Preserve
positivity and consider log-space or exact invariants. Track covariance of shared
remainders and handle zero-variance differences deterministically.

**Experiment.** First test exact invariants and synthetic shared-source cases.
Compare predicted probabilities with Monte Carlo of the unchanged model, then
with measured errors. Report approximation failure around switching boundaries
and whether the probabilities improve decisions over a simple margin threshold.

**Sources.** [First-order incremental block-based SSTA](https://doi.org/10.1109/TCAD.2005.862751),
[Clark](https://pubsonline.informs.org/doi/10.1287/opre.9.2.145).

#### F4-uq-3: Calibrate shortlist risk rather than assuming a near-best band is confidence {#F4-uq-3}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-3) (historical text contains known errors).

**Proposal.** Calibrate a nested set of candidates so the measured regret of its
best member meets a specified risk target. Keep this set-level guarantee distinct
from the behavior of any later tie-break or measurement policy.

**Evidence.** Conformal risk control gives an expected-loss upper guarantee under
its stated assumptions. Its tightness result additionally needs i.i.d. data,
nonnegative losses, and no jump at a fixed threshold with positive probability.
Origami's default relative band is 1%, using strict `<`; a proposed closed
`<=` set is a deliberate policy change. Exact score ties make the additional
no-atom assumption questionable. The original “about 0.01 slack” statement cannot
be used unconditionally.

**Conditions and limits.** A hand-selected regression suite is not automatically
exchangeable with future production shapes. Guaranteeing the best member of a
set does not guarantee the finally selected member unless the selection procedure
is included in the loss. Adaptive reuse, distribution shift, and business weights
need explicit treatment. Kennedy–O'Hagan discrepancy is a separate diagnostic
idea, not an automatic extension of the conformal guarantee.

**Experiment.** Define a workload distribution, bounded measured regret loss, and
nested candidate sets before calibration. Test expected loss, set size, ties,
and final-selection regret on independent shapes. Compare the result with fixed
top-k and the existing band without claiming per-shape certainty.

**Sources.** The original audit retains the conformal-risk-control theorem checks,
the confirmed Beta sizing calculation, and the separately unverified venue and
Kennedy–O'Hagan details.

#### F4-uq-4: Allocate measurements using a calibrated model prior {#F4-uq-4}

*Underlying technique label from original run:* emerging | *Proposed uses:* graph-compile, library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-4) (historical text contains known errors).

**Proposal.** Use Origami predictions and measured residuals to initialize a
ranking-and-selection procedure. Allocate additional measurements where their
expected decision value is high and stop at a defined budget or decision criterion.

**Evidence.** Bayesian optimization, OCBA, and knowledge-gradient methods motivate
this direction. Willemsen's reported 35 repetitions repeat complete tuning runs,
not each individual kernel timing; random search was repeated 100 times. The
paper argues that fabricated observations for invalid configurations distort
surrogates; the cited passage is not a measured ablation. Origami's sentinel
becomes that kind of fake observation only if a downstream learner ingests it.

**Conditions and limits.** Separate infeasibility from measured cost and prediction
uncertainty. OCBA effort-reduction headlines and several allocation formulas were
not confirmed in the saved check. A hypothesis about Inductor's small measurement
budget must be verified against a pinned consumer. Correlated model errors,
execution noise, and compile failures need separate treatment.

**Experiment.** Replay a fully observed tuning matrix at small budgets, with
independent timing repeats where noise matters. Compare top-k order, random,
and adaptive allocation, including algorithm overhead and stopping mistakes.
Reserve exploratory measurements so the prior cannot permanently hide a better
candidate. Then test the policy in the actual consumer.

**Sources.** The original source audit records the Bayesian-tuning, OCBA, and
knowledge-gradient references, including which numerical claims remained unverified.

#### F4-uq-5: Compare model fidelities before building a ladder {#F4-uq-5}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-5) (historical text contains known errors).

**Proposal.** Treat estimation, Formocast, and hardware measurement as candidate
evaluation methods. Measure their information and cost, then decide whether an
adaptive combination is worthwhile. Co-kriging or a value-of-information model is
optional; a simple calibrated policy is a baseline.

**Evidence.** GPTuneBand reports improvements on some tasks, not uniform dominance.
In grouped rows 5 and 6, single-fidelity GPTune roughly ties or beats it; TPE's
grouped range is 1.13–1.19. The MFEM approximately 1.7× gain is relative to default
parameters, not GPTune. Medical-decision value-of-information studies establish a
different application context. Origami's simulation dispatch exists, but no saved
measurement establishes that Formocast ranks better than estimation.

**Conditions and limits.** Estimation returns cycles and the current Formocast
wrapper returns microseconds. Establish units, target coverage, clock assumptions,
and comparable candidate semantics before fitting residuals or ordering results.
Simulation consumes candidate WGM while estimation predicts WGM internally;
that difference is not solely a change in numerical fidelity. A more expensive
model can introduce different bias.

**Experiment.** Evaluate both modes on the same supported configurations, with
backend parameters complete, and collect hardware measurements for a subset.
Report disagreement, regret, evaluation cost, and failure domains. Compare an
adaptive policy with uniform estimation and uniform simulation on held-out cases.

**Sources.** The original audit retains GPTuneBand and Strong's source checks.
The local dispatch and unit behavior are in `gemm.cpp:2621` and
`gemm.cpp::compute_formocast_latency`.

#### F4-uq-6: Tail-risk change gates and diverse shortlists {#F4-uq-6}

*Underlying technique label from original run:* emerging | *Proposed uses:* regression-testing, runtime-selection, graph-compile, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-6) (historical text contains known errors).

**Proposal.** Evaluate a model change over an explicitly weighted workload set,
using both mean regret and conditional value at risk (CVaR). Select shortlists
for complementary coverage rather than assuming adjacent ranks provide diversity.

**Evidence.** Rockafellar and Uryasev provide CVaR optimization and finite-scenario
formulations. For discrete weighted losses, the atom crossing the quantile must
be included fractionally; a naive mean of a fixed number of worst shapes can be
wrong. Huberman's portfolio work uses mean and standard deviation, not a Sharpe
ratio. The local baseline review confirms that all 18,400 rows devote the first
three positions to one base configuration with WGM 1, 4, and 8. The top five need
not share one macrotile.

**Conditions and limits.** Configuration diversity is not evidence of independent
error or better coverage. Define base identity and retain variants whose behavior
differs in the executable backend. Business weights and tolerated tail loss are
policy inputs. Model error and measurement noise are not interchangeable; a
portfolio analogy does not require running competing kernels concurrently.

**Experiment.** Compare truncation, WGM-aware grouping, simple diversity quotas,
and a coverage objective on measured candidate matrices. Validate weighted CVaR
on small hand-computable examples and held-out shapes. Report both missed winners
and the cost of additional measurements.

**Sources.** [CVaR formulation](https://sites.math.washington.edu/~rtr/papers/rtr179-CVaR1.pdf).
The original audit retains the portfolio and SATzilla leads with their verification limits.

#### F4-uq-7: Sample boundaries and regimes for regression coverage {#F4-uq-7}

*Underlying technique label from original run:* emerging | *Proposed uses:* regression-testing, offline-development, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F4-uq-7) (historical text contains known errors).

**Proposal.** Combine representative workload samples with neighbours of tile,
wave, and branch boundaries. Use covering arrays for selected categorical axes
and dense differential evaluation when the CPU model is cheap enough.

**Evidence.** Combinatorial-testing studies demonstrate interaction coverage in
other software domains; several medical/browser figures are summaries of earlier
studies, not fresh results in the cited paper. Multi-element polynomial-chaos
work addresses discontinuous functions, but does not validate quadrature as a
kernel-winner test strategy. The saved local source has 200 shape entries, seven
architecture baseline files, and top-five results.

**Conditions and limits.** Integration accuracy does not imply discovery of narrow
winner regions or rare regressions. Quadrature can remain useful for an explicitly
defined expectation or uncertainty calculation. Covering arrays over raw numeric
sizes can miss arithmetic thresholds; derived regimes need validation too.
Do not treat a recalled comparison of t-wise and random sampling as established
without checking the source body.

**Experiment.** Compare existing shapes, random/logarithmic sampling, boundary
pairs, and mixed categorical coverage against known historical or injected model
changes. Measure distinct failures, selected-kernel changes, and execution time.
Where hardware measurements are scarce, distinguish model-change detection from
evidence that the change is a performance regression.

**Sources.** [Combinatorial-testing study](https://csrc.nist.gov/CSRC/media/Projects/automated-combinatorial-testing-for-software/documents/kuhn-wallace-gallo-tse-preprint.pdf),
[Multi-element polynomial chaos](https://www.math.lsu.edu/~xlwan/papers/journal/megpc1.pdf).

### F5-cpp: C++ extensibility and Python-to-C++ model authoring

**Cards.**

- [F5-cpp-1](#F5-cpp-1) Choose extension axes before choosing dispatch machinery
- [F5-cpp-2](#F5-cpp-2) One model evaluated by several algebras
- [F5-cpp-3](#F5-cpp-3) A cost-query interface with explicit validity and target behavior
- [F5-cpp-4](#F5-cpp-4) Generate specialized C++ from owner-authored models
- [F5-cpp-5](#F5-cpp-5) A versioned cost-expression tape with interchangeable evaluators
- [F5-cpp-6](#F5-cpp-6) An explicit binary boundary for independently released models
- [F5-cpp-7](#F5-cpp-7) Declare fields once while keeping their semantics explicit

#### F5-cpp-1: Choose extension axes before choosing dispatch machinery {#F5-cpp-1}

*Underlying technique label from original run:* established | *Proposed uses:* library-build, runtime-selection, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-1) (historical text contains known errors).

**Proposal.** Separate the workload types a model understands from the operations
the selection framework needs. Let independently owned models adapt their types
to an explicit prediction operation. Keep common units, identity, errors, and
lifetime rules at the boundary.

**Evidence.** Wadler's expression problem frames extension of both data cases and
operations. Iglberger's examples distinguish Strategy's “how” from Command's
“what” and demonstrate value-based implementations, variant visitors, and type
erasure. These patterns do not mandate inheritance or make every axis open. The
multimethod study includes hand-built standard-C++ dispatch tables as well as
compiler/preprocessor implementations; its fast results are not exclusively from
EDG/Omm. Loki, Cmm, and DoubleCpp are different mechanisms and cannot be grouped
under one “library-only” slowdown claim.

**Conditions and limits.** Keeping owner-defined workloads open is a proposed
dependency rule grounded in the meeting, not an Iglberger prescription for
Origami. An open model set need not imply a universal configuration record or
stable binary plugins. Current `problem_t` has `q_heads` but lacks `kv_heads` and
`head_dim`; the `kv_heads` debug text is inside a block comment, not a confirmed
logging-build defect.

**Experiment.** Implement the same extension scenario with templates, an owning
erased model value, and a closed variant. Add one external workload and one new
operation, recording edits, rebuild scope, diagnostics, lifetime complexity, and
measured call overhead. Choose based on actual extension ownership.

**Sources.** [Expression problem](https://homepages.inf.ed.ac.uk/wadler/papers/expression/expression.txt),
[Iglberger examples](https://github.com/igl42/cpp_software_design),
[Open multimethods](https://www.stroustrup.com/multimethods.pdf).

[Read the visual/code pilot as a separate page](design-walkthrough-attention-2026-10-03.html).

##### Visual/code pilot: the attention selection boundary {#attention-design-pilot .pilot-title}

**Worked design example · proposed alternative, not a production patch.**
This is the first of [four connected design walkthroughs](design-walkthroughs-2026-10-03.html).

An attention developer and a GEMM developer both need to choose among candidate
GPU kernels. They can share the machinery that collects costs and orders candidates
without necessarily sharing the fields that describe those candidates. Today's
Origami interface couples these two choices: it accepts a common set of records,
and its ranker interprets some of their fields as GEMM tile geometry. GEMM means
general matrix-matrix multiplication; a tile is a block of matrix work.

The consequence appears when adding a workload, not when adding more candidates.
An attention developer may need separately named query and key/value head counts.
A reduction developer may have a block size but no matrix tile at all. Through
the current interface, they must extend the shared representation or translate
their concepts into the fields it already understands. Selecting a different cost
model does not remove that requirement.

This example tests a narrower alternative: **let each workload define its
candidates and cost evaluator, and let the common ranker operate on their results**.
It demonstrates reuse without a shared workload enumeration. It does not attempt
to improve the attention equations or make selection faster.

At **37:52** in the October 2 developer meeting, Ryan described `config_t` as
“really just a GEMM config.” At **39:41**, he clarified that the attention
implementation itself was fine; expressing its configuration through that
interface was the issue. Keeping the existing interface also avoided breaking
hipBLASLt. At **44:15**, he described a future in which the library that owns an
algorithm also owns its heuristic. Those statements define the design problem:
allow that ownership to grow without making every new workload a change to the
shared selection code.

###### 1. Keep ranking shared; let workload descriptions differ {#attention-boundary .pilot-step}

Follow an attention request down each column. On the left, it enters records
defined by Origami, passes through a central model choice, and reaches a ranking
policy that reads matrix-tile fields. On the right, the attention owner retains
its own records and supplies the evaluator and policy. The shared code still
collects results and invokes the ordering operation.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="attention-flow-title attention-flow-desc">
<title id="attention-flow-title">Current and proposed attention selection boundaries</title>
<desc id="attention-flow-desc">Today, attention passes through shared GEMM-shaped records, central model dispatch, and a tile-specific ranking policy. The pilot keeps attention types and evaluation with their owner and supplies a policy to a generic typed ranker.</desc>
<defs><marker id="attention-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466"/></marker></defs>
<rect width="1040" height="950" fill="white"/>
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5"/>
<text x="20" y="42" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="27" font-weight="bold"><tspan x="20" dy="0">One ranking operation; different workload vocabularies</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — isolated pilot</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Caller: attention settings</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">problem_t + config_t</tspan><tspan x="260" dy="28.75">GEMM-shaped vocabulary</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Central model_t dispatch</tspan><tspan x="260" dy="28.75">capacity checks + evaluation</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Shared ranking policy</tspan><tspan x="260" dy="28.75">reads mt + GEMM intensity</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">prediction_result_t</tspan><tspan x="260" dy="28.75">contains config_t</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Caller: attention settings</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Owner-defined request</tspan><tspan x="780" dy="28.75">AttentionProblem / Config</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Bound evaluator</tspan><tspan x="780" dy="28.75">Config → optional cost</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Generic rank_candidates</tspan><tspan x="780" dy="28.75">caller-chosen ordering</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Ranking&lt;AttentionConfig&gt;</tspan><tspan x="780" dy="28.75">accepted + rejected</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#attention-flow-arrow)"/>
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Adding a workload reaches shared code.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Add owner types without a central model enum.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2"/>
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2"/>
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2"/>
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show request/result flow, not compile-time dependencies.</tspan></text>
</svg>
<figcaption>The important change is who defines the candidate and interprets its
fields—not the number of stages. Gray identifies caller/workload-owner code;
teal identifies Origami library code, existing or proposed.</figcaption>
</figure>

The model equations are deliberately outside this diagram. Changing which code
owns an interface does not establish that the model behind it predicts accurately.

###### 2. Here is the code today {#attention-current-code .pilot-step}

**Observed source, not pseudocode.** The following excerpts are extracted during
rendering from commit `413bdefb94ab43c65c944a345c7fdae123f53827`. Local edits to the
current implementation cannot silently change these historical examples.

Start with the helper's signature, then its two branches. Choosing attention
changes the checks and the function called; it does not change the argument types:

`src/origami/origami.cpp:632–656` — complete helper:

```cpp
double compute_ranked_latency(const problem_t& problem,
                              const hardware_t& hardware,
                              const config_t& config,
                              model_t model,
                              bool non_temporal_a_available = true,
                              bool non_temporal_b_available = true) {
  if (model == model_t::attention) {
    if (!attention::check_rf_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "Register File (RF) capacity exceeded");
      return kRejectedLatency;
    }
    if (!attention::check_lds_capacity(hardware, config.mt, problem.a_dtype)) {
      log_config_rejection(config, "LDS capacity exceeded");
      return kRejectedLatency;
    }
    return attention::compute_total_latency(problem, hardware, config);
  }

  if (!gemm::check_lds_capacity(hardware, config.mt, problem.a_dtype, problem.b_dtype)) {
    log_config_rejection(config, "LDS capacity exceeded");
    return kRejectedLatency;
  }
  return gemm::compute_total_latency(
      problem, hardware, config, non_temporal_a_available, non_temporal_b_available);
}
```

Both branches accept the same `problem_t` and `config_t`. That lets the existing
caller use one interface, but also makes the shared types the limit of what it can
express directly. A new evaluator with its own request and configuration types
cannot participate through this function without a conversion or interface change.
`model_t` is a central enumeration in `include/origami/types.hpp:223`. The current
request has `q_heads` (`types.hpp:700`) but no independently named `kv_heads` or
`head_dimension` fields. An attention-specific type could name those quantities
separately; adding an enum value alone cannot do that.

That is only half the dependency. After evaluation, `rank_configs` itself defines
this tie-breaking calculation; it is not inside the GEMM branch:

`src/origami/origami.cpp:711–721` — lambda inside `rank_configs`:

```cpp
  auto compute_arithmetic_intensity = [](const config_t& config) -> double {
    const auto MT_M = config.mt.m;
    const auto MT_N = config.mt.n;
    const auto MT_K = config.mt.k;

    const double flops          = static_cast<double>(2ull * MT_M * MT_N * MT_K);
    const double memory_traffic = static_cast<double>(MT_M * MT_K + MT_N * MT_K + MT_M * MT_N);

    if (memory_traffic == 0.0) return 0.0;
    return flops / memory_traffic;
  };
```

The formula estimates GEMM arithmetic intensity: arithmetic work divided by an
estimate of memory traffic. The subsequent near-best sorting uses it, followed
by tile/occupancy preferences (`origami.cpp:760–835`). Thus, **changing only the
dispatch function does not make selection workload-independent**. The public
result also contains `config_t`, so input and output both retain that vocabulary.

Suppose we add a reduction evaluator next. Even if we add a dispatch branch,
the surrounding path still expects `config_t` and computes preferences from its
matrix-tile fields. We have added a model, but we have not separated the shared
ranking task from one workload's representation and selection preferences.

| Requested extension | Shared code or convention that must accommodate it |
| --- | --- |
| Independently meaningful attention parameters | Shared request/configuration representation or an encoding convention |
| A new workload evaluator | The central model choice, dispatch, and workload-specific acceptance checks |
| Workload-specific near-best preferences | The shared ranker's geometry-dependent policy |
| Preserve the original candidate type in the result | The result representation, which currently contains `config_t` |

This is the sense in which the design has trouble scaling to independently owned
workloads: an owner cannot always confine an extension to its own model and types.
The source identifies where coordination is needed; it does not measure the time
that coordination costs or show a runtime slowdown.

###### 3. Alternative: share an operation, not a record {#attention-alternative .pilot-step}

**Proposed, compiled C++17 example.** Keep the operation common—evaluate these
candidates, separate rejected results, then order the accepted results—but stop
requiring the ranker to understand what a candidate means.

The first change is at the input. The attention owner defines the fields its
evaluator understands instead of placing them in a shared GEMM-oriented record.
These small example types omit data types, masking, layout, device details, and
kernel scheduling parameters; they illustrate ownership, not a complete attention API.

```cpp
struct AttentionProblem {
    std::size_t query_length;
    std::size_t kv_length;
    std::size_t query_heads;
    std::size_t kv_heads;
    std::size_t head_dimension;
};

struct AttentionConfig {
    std::size_t query_tile;
    std::size_t kv_tile;
};
```

The second change is at the output. `Scored<Config>` keeps the original
configuration type, so the caller gets its own candidate back rather than a
`config_t` it must decode. The common information is small: the candidate's cost
and input position, or a reason that no usable cost was returned.

```cpp
struct RelativeCost {
    double value;
};

template<class Config>
struct Scored {
    Config config;
    RelativeCost cost;
    std::size_t input_index;
};

enum class Rejection { unsupported, invalid_score };

struct Rejected {
    std::size_t input_index;
    Rejection reason;
};

template<class Config>
struct Ranking {
    std::vector<Scored<Config>> accepted;
    std::vector<Rejected> rejected;
};
```

`RelativeCost` means a finite, nonnegative score for which lower is better.
All scores in a call must use one coherent scale. This name does not convert
cycles to microseconds or make different models comparable. Input positions
identify candidates only within that call.

The third change removes workload decisions from the loop. `Evaluate` supplies
the meaning of a candidate; `Order` supplies the selection preference. The loop
itself never reads a matrix dimension or attention field:

```cpp
template<class Config, class Evaluate, class Order>
Ranking<Config> rank_candidates(const std::vector<Config>& configs,
                                Evaluate evaluate, Order order) {
    static_assert(std::is_same_v<std::invoke_result_t<Evaluate&, const Config&>,
                                 std::optional<RelativeCost>>);
    Ranking<Config> result;
    result.accepted.reserve(configs.size());
    result.rejected.reserve(configs.size());
    for (std::size_t index = 0; index < configs.size(); ++index) {
        const auto cost = std::invoke(evaluate, configs[index]);
        if (!cost) {
            result.rejected.push_back({index, Rejection::unsupported});
        } else if (!std::isfinite(cost->value) || cost->value < 0.0) {
            result.rejected.push_back({index, Rejection::invalid_score});
        } else {
            result.accepted.push_back({configs[index], *cost, index});
        }
    }
    std::invoke(order, result.accepted);
    return result;
}
```

There is no missing global model switch here. The caller provides an evaluator
that already holds the relevant problem, hardware description, and calibration.
It can also hold context derived from the **whole candidate set**. Today's GEMM
path needs such context: it scans all candidates for cache hints before prediction
(`origami.cpp:676–685`). A real adapter must carry that information into its
evaluator rather than silently change the model's behavior.

The example copies configuration values and invokes each evaluator once per
candidate per call. It does not mutate the input vector. It is not optimized for
large configurations; owning handles or indices could be evaluated later if
copying is expensive. Evaluator and policy exceptions propagate to the caller.

###### 4. Change the policy, not the model {#attention-policy .pilot-step}

Moving evaluation out of the ranker is not enough; the old ranker also owns
GEMM-specific preferences. The proposed `Order` argument addresses that second
dependency. One caller can ask for the lowest score, while another can apply a
defined preference among nearly equal scores. Neither needs to change the evaluator.

The lowest-cost policy delegates to the standard library. Invalid/non-finite
scores have already been separated, and exact equal scores retain their input order:

```cpp
struct LowestCost {
    template<class Config>
    void operator()(std::vector<Scored<Config>>& rows) const {
        std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) {
            return left.cost.value < right.cost.value;
        });
    }
};
```

A second, **illustrative attention-owner policy** first sorts by cost, then
prefers a larger query tile among candidates strictly less than 1% above the
global best. If the best cost is zero, only zero-cost candidates enter the group.
This is not a claim that larger query tiles are better on a GPU.

```cpp
struct NearBestLargerQueryTile {
    void operator()(std::vector<design_pilot::Scored<AttentionConfig>>& rows) const {
        design_pilot::LowestCost{}(rows);
        if (rows.empty()) return;
        const double best = rows.front().cost.value;
        const auto end = std::find_if(rows.begin(), rows.end(), [best](const auto& row) {
            return best == 0.0 ? row.cost.value != 0.0
                               : (row.cost.value - best) / best >= 0.01;
        });
        std::stable_sort(rows.begin(), end, [](const auto& left, const auto& right) {
            return left.config.query_tile > right.config.query_tile;
        });
    }
};
```

The code makes two separate decisions: first which candidates are close enough
to consider, then which of those candidates to prefer. The first decision is
anchored to the global best; the second uses an exact comparison of query-tile
sizes. Pairwise “within 1%” is never used as an equality rule inside `std::sort`.
No multidimensional sorting library is needed for this policy.

This follows Iglberger's **Strategy intent**: vary *how* evaluation or ordering
is done while keeping the operation defined. Callable values are the mechanism;
inheritance, virtual dispatch, and a Command abstraction are not prerequisites.
An owner can introduce new configuration and callable types without extending
a central enum: those are the open sets in this source-level design. Cost and
rejection results still have shared definitions that all participants must honor.
Independent binary plugins would require additional compatibility rules.

###### 5. A concrete result—and exactly what it proves {#attention-result .pilot-step}

To check that the responsibilities really are separate, keep the problem,
candidates, and costs fixed and change only the policy. The executable uses a
**fixture evaluator**: a small lookup table of invented costs for testing, not
measurements or an attention formula. It supplies costs for three configurations
and reports the fourth as unsupported.

```cpp
    const AttentionProblem problem{2048, 2048, 32, 8, 128};
    const std::vector<AttentionConfig> candidates{{64, 64}, {128, 64}, {256, 64}, {32, 32}};
    const FixtureAttentionEvaluator evaluate{
        problem, {{{64, 64}, {100.0}}, {{128, 64}, {100.5}}, {{256, 64}, {103.0}}}};

    const auto cheapest = rank_candidates(candidates, evaluate, LowestCost{});
    const auto near_best = rank_candidates(candidates, evaluate, NearBestLargerQueryTile{});
```

| Query tile / key-value tile | Fixture relative cost | Lowest-cost position | Near-best position |
| --- | --- | --- | --- |
| 64 / 64 | 100.0 | 1 | 2 |
| 128 / 64 | 100.5 | 2 | 1 |
| 256 / 64 | 103.0 | 3 | 3 |
| 32 / 32 | Unsupported by fixture | Rejected | Rejected |

```text
lowest cost: 64@100 128@100.5 256@103 | rejected=1
near-best larger query tile: 128@100.5 64@100 256@103 | rejected=1
```

The policies answer different questions. “Which has the lowest cost?” selects
64. “Which has the largest query tile within the allowed cost increase?” selects
128. Both retain the same costs. The 256 tile stays outside the near-best group
despite being larger, which shows that the preference does not override its limit.

The extension test addresses the original design problem more directly. It adds
a `ReductionConfig` with no matrix or attention fields, supplies a separate
evaluator, and ranks it without editing `ranking.hpp`. The attention evaluator
cannot accidentally accept that configuration: it is not a valid C++ invocation.

**What the example establishes:** the shared ranker no longer needs a new branch
or field interpretation to accept that new workload. Its owner supplies the
configuration and evaluator, and can supply a policy if lowest cost is not the
desired rule. Candidate types survive from input to output, while shared ordering
and rejection behavior can be tested without a GPU. That is the demonstrated
payoff—not a predicted speedup.

**What it does not unlock yet:** a production attention model using the new
fields, an unchanged hipBLASLt adapter, graph-fusion cost composition, stable
binary plugins, or lower build/runtime cost. Templates instantiate the generic
loop for each type combination and may increase code size. No expression-template
layer is justified by this example: it moves ownership boundaries, not arithmetic
evaluation or binding time.

###### 6. Migration boundary: do not silently replace today's policy {#attention-migration .pilot-step}

The experiment answers whether ranking can be shared across different candidate
types. It does not answer whether an existing caller can switch without observing
a behavior change. In particular, the pilot is **not a drop-in replacement** for
`rank_configs`:

| Behavior | Current public path | Pilot |
| --- | --- | --- |
| Empty input | Throws | Returns empty accepted/rejected lists |
| Every candidate rejected | Ranks the rejected list as a legacy fallback | Returns no accepted candidates; caller decides what to do |
| Selection preferences | Existing near-best intensity/tile/occupancy sequence | Explicit supplied policy; examples are alternatives, not parity implementations |
| Workload capability | Current model checks and equations | Fixture checks and table lookup only |

Keep the current entry point and its tests unchanged during a first integration.
Add a typed experimental path alongside it. A later compatibility adapter would
need to preserve the legacy error/fallback rules, configuration identity, candidate
context, and the complete ordering sequence—not only the initial latency sort.

Before moving a production caller, require:

1. **Behavior parity:** identical full ordering and rejection/fallback behavior
   on the existing GEMM baselines, including empty and all-rejected cases.
2. **Real attention support:** owner-approved field meanings, capability checks,
   equations, and representative inputs. New field names alone are insufficient.
3. **Cost of abstraction:** measured selection time, allocations, object size,
   and build time against the current path. No benefit is assumed.

The unchanged legacy path can remain while the attention path is evaluated or
discarded. No production header, binding, or model was changed for this document.

###### 7. Inspect and reproduce this pilot {#attention-reproduce .pilot-step}

Files live under `shared/origami/docs/archive/research-2026-10-03/walkthrough-attention/`:

- `ranking.hpp`: reusable ranking operation and lowest-cost policy.
- `attention_fixture.hpp`: owner-defined types, invented-cost evaluator, and alternative policy.
- `example.cpp`: the four-candidate example printed above.
- `test.cpp`: extension, policy, ordering, rejection, ownership, and boundary checks.
- `boundary.excalidraw`: editable diagram; `boundary.svg`: inline HTML rendition.

From the repository root, using a C++17 compiler, without ROCm or a GPU:

```sh
pilot=shared/origami/docs/archive/research-2026-10-03/walkthrough-attention
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O2 "$pilot/example.cpp" -o /tmp/origami-attention-example
/tmp/origami-attention-example
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -O2 "$pilot/test.cpp" -o /tmp/origami-attention-test
/tmp/origami-attention-test
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py
```

The renderer inserts the actual sample source into this explanation. It never
executes the C++ program during a documentation rebuild. The fixture's printed
output is checked separately against the document.

###### 8. The minimum standard for the next example {#attention-review-format .pilot-step}

This walkthrough establishes the minimum presentation standard for subsequent
examples: **developer need → current flow → exact code → concrete limitation →
alternative code → demonstrated capability → limits and migration evidence**.
The prose must connect those steps, not leave readers to infer the argument from
a diagram or a listing. The reusable requirements are recorded in
[the visual/code walkthrough standard](archive/visual-code-walkthrough-standard.md).

For this example, the argument is specific: today's selection path shares both
the ranking task and GEMM-shaped assumptions; the alternative shares the task
while letting owners define candidates, evaluation, and preference. The tests
demonstrate that separation. A real attention adapter and compatibility evidence
are still needed before adopting it.

Accepting this explanation format does not select this architecture. The research
remains divergent, and the same standard applies to competing designs.

Continue with [prediction outcomes](design-walkthrough-outcomes-2026-10-03.html):
an optional cost makes the evaluator replaceable, but does not yet explain why
a candidate has no estimate or distinguish that from a selection preference.


#### F5-cpp-2: One model evaluated by several algebras {#F5-cpp-2}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, offline-development, hardware-design, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-2) (historical text contains known errors).

**Proposal.** Write a model slice over an evaluation interface and instantiate it
for ordinary numbers, concrete branch recording, derivatives, graph construction,
or sound enclosures. Make the static/dynamic input split explicit for each use.

**Evidence.** Tagless-final and object-algebra work demonstrates multiple
interpretations of one term. Oliveira and Cook's Combine supports evaluating two
algebras in one pass; their discussion resolves the naive combinators' extension
problem using bounded generics. It is not a negative result establishing that
composition cannot be extended. JAX's abstract tracing under `jit` restricts
value-dependent Python control flow, while `grad` can use ordinary control flow.
The restriction does not apply uniformly to every generic numeric type.

**Conditions and limits.** Ordinary values, dual values with a primal component,
and concrete branch recorders can follow the current concrete branch. A symbolic
graph builder, or an interval straddling a condition, must represent alternatives,
split the domain, or decline analysis. If M/N/K vary across an enclosure, their
ceil/modulo counts cannot remain fixed concrete values unless the domain is split
accordingly. Outward rounding and valid branch coverage are required for certificates.

**Experiment.** Port one combining layer and compare double results with the
original code. Add a branch recorder, then one analysis algebra. Test both sides
of control-flow boundaries and measure code size, build time, evaluation cost,
and author effort. Treat dual-number derivatives and interval certificates as
different semantic obligations.

**Sources.** [Finally Tagless](https://okmij.org/ftp/tagless-final/JFP.pdf),
[Object algebras](https://www.cs.utexas.edu/~wcook/Drafts/2012/ecoop2012.pdf),
[JAX control flow](https://docs.jax.dev/en/latest/control-flow.html),
[Adept](https://github.com/rjhogan/Adept-2).

#### F5-cpp-3: A cost-query interface with explicit validity and target behavior {#F5-cpp-3}

*Underlying technique label from original run:* established | *Proposed uses:* runtime-selection, library-build, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-3) (historical text contains known errors).

**Proposal.** Use LLVM's cost-query interface as an example of separating consumer
queries, target behavior, and result validity. Select implementation machinery
after deciding ownership and compatibility requirements.

**Evidence.** LLVM TTI offers cost kinds and InstructionCost, whose ordering places
valid costs before invalid ones but can still distinguish stored values among
invalid costs. The saved source history records a 2025 move from concept/model
type erasure to PImpl plus a virtual base. This is a concrete design evolution,
not evidence that one dispatch pattern is universally superior. Target-specific
normalization means costs are not automatically interchangeable across targets
or query kinds.

**Conditions and limits.** Origami policy exclusions should not be conflated with
LLVM invalidity or backend infeasibility. A typed invalid value can preserve a
legacy numeric ordering only under an explicitly defined compatibility policy;
that is an Origami inference, not a published LLVM result. Returning cost components
does not justify adding them unless their composition semantics allow it.

**Experiment.** Add a side-channel status/reason record while leaving rankings
unchanged. Compare a templated model with an erased or virtual facade on realistic
candidate counts. Record installed-consumer compatibility and build dependencies,
then expose only queries whose cost semantics can be documented and tested.

**Sources.** [TTI history](https://api.github.com/repos/llvm/llvm-project/commits/bb1765179e),
[TTI](https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Analysis/TargetTransformInfo.h),
[InstructionCost](https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Support/InstructionCost.h).

#### F5-cpp-4: Generate specialized C++ from owner-authored models {#F5-cpp-4}

*Underlying technique label from original run:* speculative | *Proposed uses:* library-build, runtime-selection, graph-compile, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-4) (historical text contains known errors).

**Proposal.** Allow Python model authoring to emit C++ at library build time.
Specialize genuinely fixed hardware facts and precompute configuration-only
terms, while retaining runtime workload and execution limits. Compare tables
with per-configuration code before choosing either.

**Evidence.** Halide Generators, LMS, and SymPy code generation offer staging
precedents. Halide's generated output options include `stmt_html`, and generated
objects include a runtime. DietCode's abstract establishes a shape-generic search
space/model and reports scheduling/performance improvements; it does not itself
establish the detailed micro-kernel/adaptation split used by the original proposal.
That split remains an analogy based on the earlier evidence run.

**Conditions and limits.** A gfx architecture name may not determine CU count,
execution budget, or every hardware fact. Runtime specialization is not C++
constant evaluation simply because a graph compiler invokes it. Generating one
function per architecture/configuration pair can inflate code size and build time.
Both generated and generic paths must preserve candidate-set context and the
same policy/model revision.

**Experiment.** Profile the existing selector, then generate one cost slice with
fixed architecture coefficients and table-backed configuration terms. Compare
against both generic C++ and a more aggressively specialized version. Measure
build cost, object size, cold and warm evaluation, and numerical/ranking parity.
Make no assumptions about Ryan's unseen DSL representation.

**Sources.** [Halide Generators](https://raw.githubusercontent.com/halide/Halide/main/tutorial/lesson_15_generators.cpp),
[LMS](https://scala-lms.github.io/), [SymPy code generation](https://docs.sympy.org/latest/modules/codegen.html),
[DietCode abstract](https://proceedings.mlsys.org/paper_files/paper/2022/hash/f89b79c9a28d4cae22ef9e557d9fa191-Abstract.html).

[Read this worked design as a separate page](design-walkthrough-binding-2026-10-03.html).

##### Worked design: Input binding: compile-time specialization versus runtime reuse {#binding-design-walkthrough .pilot-title}

**Worked design experiment · proposed alternative, not a production patch.**
Origami predicts the cost of candidate GPU kernels on the CPU. If a caller evaluates
many candidates or requests, some inputs repeat while others change. The useful
performance question is not “can these structs become templates?” It is “which
work can we stop repeating, and when do we know enough to stop repeating it safely?”

The meeting raises this distinction at **39:41**, separating hardware, configuration,
and problem inputs. At **42:02**, the TorchInductor discussion describes inputs
known during graph compilation. Those inputs can be available before a graph runs
while still arriving at an already compiled C++ library as runtime data.

This walkthrough compares compile-time bindings with ordinary runtime preparation
and cached results. A small host benchmark finds that preparation matches the
combined hardware/configuration specialization on its changing-problem fixture.
That is evidence for testing reuse first—not evidence that templates never help,
or that the full Origami selector has become faster. No production code changes.

###### 1. Choose when each input becomes fixed {#binding-boundary .pilot-step}

**Binding** means supplying an input and promising it remains unchanged for a
particular evaluator or request. C++ compile-time binding lets a compiler see a
constant. Runtime binding stores a value for reuse without generating new machine
code. Both can remove repeated work, but their costs and validity rules differ.

<figure>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1040 950" role="img" aria-labelledby="binding-flow-title binding-flow-desc">
<title id="binding-flow-title">Bind stable inputs; keep changing inputs explicit</title>
<desc id="binding-flow-desc">Current GEMM context caches values within an evaluation. The proposal checks which inputs remain stable, then reuses runtime preparation or an already compiled specialization. Changed inputs require preparation again or a generic fallback; runtime selection does not instantiate templates.</desc>
<defs><marker id="binding-flow-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#636466" /></marker></defs>
<rect width="1040" height="950" fill="white" />
<rect x="20" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5" />
<rect x="540" y="80" width="480" height="740" rx="10" stroke="#868e96" fill="#E9ECEF" stroke-width="2" stroke-dasharray="8 5" />
<text x="20" y="40" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="25" font-weight="bold"><tspan x="20" dy="0">Bind stable inputs; keep changing inputs explicit</tspan></text>
<text x="40" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="40" dy="0">TODAY — observed code</tspan></text>
<text x="560" y="122" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="22" font-weight="bold"><tspan x="560" dy="0">PROPOSED — worked example</tspan></text>
<rect x="60" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2" />
<rect x="60" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="60" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="60" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="60" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="580" y="155" width="400" height="80" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2" />
<rect x="580" y="285" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="580" y="415" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="580" y="545" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<rect x="580" y="675" width="400" height="80" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<text x="260" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Hardware + config + problem</tspan></text>
<text x="260" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Per-call context</tspan><tspan x="260" dy="28.75">caches within this evaluation</tspan></text>
<text x="260" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Compute dependent terms</tspan><tspan x="260" dy="28.75">from all three input records</tspan></text>
<text x="260" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Evaluate phase arithmetic</tspan><tspan x="260" dy="28.75">return a numeric cost</tspan></text>
<text x="260" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="260" dy="0">Next prediction request</tspan><tspan x="260" dy="28.75">rebuild its context</tspan></text>
<text x="780" y="203.625" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Owner declares stable inputs</tspan></text>
<text x="780" y="319.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Check dependencies</tspan><tspan x="780" dy="28.75">and specialization compatibility</tspan></text>
<text x="780" y="449.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Prepare runtime values</tspan><tspan x="780" dy="28.75">or select compiled variant</tspan></text>
<text x="780" y="579.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Evaluate the same formula</tspan><tspan x="780" dy="28.75">with remaining dynamic inputs</tspan></text>
<text x="780" y="709.25" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="23" font-weight="normal" text-anchor="middle"><tspan x="780" dy="0">Reuse while inputs match</tspan><tspan x="780" dy="28.75">otherwise prepare / fall back</tspan></text>
<path d="M 260 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 260 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 260 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 260 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 780 237 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 780 367 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 780 497 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<path d="M 780 627 l 0 46" fill="none" stroke="#636466" stroke-width="2" marker-end="url(#binding-flow-arrow)" />
<text x="45" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="45" dy="0">Per-call reuse is already present.</tspan></text>
<text x="560" y="793" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="18" font-weight="normal"><tspan x="560" dy="0">Prepared values need no new C++ types.</tspan></text>
<rect x="20" y="845" width="1000" height="85" rx="10" stroke="#868e96" fill="#F8F9FA" stroke-width="2" />
<text x="40" y="872" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="16" font-weight="bold"><tspan x="40" dy="0">Legend</tspan></text>
<rect x="135" y="858" width="24" height="20" rx="10" stroke="#636466" fill="#F8F9FA" stroke-width="2" />
<text x="170" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="170" dy="0">Caller / workload owner</tspan></text>
<rect x="465" y="858" width="24" height="20" rx="10" stroke="#00A3B8" fill="#D4F4F9" stroke-width="2" />
<text x="500" y="873" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="500" dy="0">Origami library (current or proposed)</tspan></text>
<text x="40" y="911" fill="#1e1e1e" font-family="Arial, sans-serif" font-size="17" font-weight="normal"><tspan x="40" dy="0">Arrows show request flow. Compiled variants exist before runtime selection.</tspan></text>
</svg>
<figcaption>The current context already shares intermediates within one prediction.
The proposal adds an explicit reuse boundary across predictions. Its compiled
variants are optional alternatives to runtime preparation, not a prerequisite.</figcaption>
</figure>

| Earliest useful binding point | Example | Available mechanism | What still changes |
| --- | --- | --- | --- |
| Library or consumer C++ compilation | A selected model algorithm or instruction family | Concrete types, `constexpr`, bounded template specialization | Numerical profiles and requests not represented by those constants |
| Device/model setup at runtime | A discovered hardware profile and calibration version | An owned prepared value; optionally select an existing compiled variant | Usable compute units, workload and candidate settings unless explicitly fixed |
| Graph compilation or selection request | Datatypes, known shape, candidate-set context | Prepare common terms or cache a complete result when every dependency is fixed | Candidate-dependent terms during a search; dynamic dimensions in later runs |
| Candidate evaluation | Tile, launch decisions and remaining dimensions | Evaluate the residual formula—the part that still depends on changing inputs | Only explicitly declared dynamic inputs |

These are binding opportunities, not four mandatory object layers. A one-shot caller
may need no preparation object. A graph compiler might retain one for many calls.
An ahead-of-time consumer could instantiate a bounded specialization instead.

###### 2. Current code: dependencies cross record boundaries {#binding-current .pilot-step}

The following excerpts are pinned to source version
`413bdefb94ab43c65c944a345c7fdae123f53827`. General matrix multiplication (GEMM)
uses a context that already computes reusable values once within an evaluation.
Even the number of usable compute units combines hardware information with a
per-problem cap; heuristics consult all three records:

`src/origami/gemm.cpp:51–66` — exact excerpt:

```cpp
context_t::context_t(const problem_t& problem, const hardware_t& hardware, const config_t& config) {
  // Effective usable CU count. Decided once here and consumed across the model
  // (launch params, occupancy, cache/epilogue/reduction estimates). A non-zero
  // problem.num_cus caps the count; 0 falls back to the full hardware count.
  n_cu              = resolve_num_cus(problem.num_cus, hardware.N_CU);
  const size_t N_CU = n_cu;

  const size_t M     = problem.size.m;
  const size_t N     = problem.size.n;
  const size_t batch = problem.batch;

  const size_t MT_M = config.mt.m;
  const size_t MT_N = config.mt.n;

  // Heuristic parameters
  heuristic = get_heuristic_params(problem, hardware, config);
```

Likewise, matrix-instruction count comes from the configuration, but instruction
latency also needs the problem's instruction datatype:

`src/origami/gemm.cpp:919–931` — exact excerpt:

```cpp
size_t compute_mt_compute_latency(const problem_t& problem,
                                  const hardware_t& hardware,
                                  const config_t& config) {
  // Compute the number of matrix instructions
  size_t N_MI = compute_number_matrix_instructions(config.mt, config.mi);
  // Latency of a single MT_MxMT_NxMT_k tile is the latency of one MI multiplied by
  // number of MI per MT_MxMT_NxMT_k.
  size_t L_MI = hardware.get_mi_latency(config.mi.m, config.mi.n, config.mi.k, problem.mi_dtype);

  size_t L_MT = L_MI * N_MI;

  return L_MT;
}
```

Therefore “hardware and configuration are fixed” does **not** establish that this
entire compute term is fixed. The datatype must be fixed too. Conversely, placing
that datatype in `problem_t` does not force it to remain dynamic if the graph
compiler already knows it.

Iteration count, tail work and utilization have another dependency pattern:

`src/origami/gemm.cpp:2187–2211` — exact excerpt:

```cpp
  const long effective_split = static_cast<long>(splitting_factor) * lsu_par_gain;
  const long k_iters = (effective_split > 1)
      ? static_cast<long>(math::safe_ceil_div(
            static_cast<size_t>(total_full_iters), static_cast<size_t>(effective_split)))
      : total_full_iters;
  const long num_main_iters = std::max<long>(k_iters - pgr, 0);
  const long num_ngll_iters = (k_iters > 0 && pgr > 1)
      ? std::min<long>(pgr - 1, k_iters - 1) : 0;
  const size_t tail_k = K % MT_K;

  // Tail-iter shape, shared by L_tail and the PGR fill term below.  Both are
  // tail_k / MT_K; computing once keeps them in sync (zero when K % MT_K == 0).
  const double tail_fraction  = static_cast<double>(tail_k) / static_cast<double>(MT_K);
  const size_t tail_sub_iters = math::safe_ceil_div(tail_k, config.mi.k);

  // K-loop issue-efficiency scale.
  const double eff_scale =
      (splitting_factor > 4) ? 1.0 : heuristic.main_loop_efficiency;

  // Edge / spatial waste penalty.  utilization is the ratio
  // of useful problem volume to launched volume; the kernel still pays for
  // the launched volume, so per-iter latency scales by 1/utilization.
  const double utilization = calculate_work_utilization(problem, config);
  const double effective_tile_penalty =
      (utilization > 1e-9) ? (1.0 / utilization) : 1.0;
```

The steady-state phase combines the terms as follows:

`src/origami/gemm.cpp:2233–2240` — exact excerpt:

```cpp
  const double L_mem_stream         = L_mem * static_cast<double>(num_main_iters);
  const double L_compute_stream     = L_compute * static_cast<double>(num_main_iters);
  const double L_compute_stream_eff = L_compute_stream * effective_tile_penalty;
  double L_main = (pgr <= 1)
      ? (L_mem_stream + L_compute_stream_eff)
      : std::max(L_mem_stream, L_compute_stream_eff);
  L_main *= eff_scale;
  L_main += L_cvt * static_cast<double>(num_main_iters) * effective_tile_penalty;
```

Repeated use of the same hardware does not make iteration counts, effective tile
penalty, memory latency or workgroup mapping hardware constants. Moving those
computations into hardware setup would change predictions when shapes or launch
decisions change. The limitation is not that current code caches nothing; it is
that this per-call context alone does not express which terms a caller may retain
across calls.

| Real term | Dependencies to establish before reuse | Plausible scope, not an established implementation |
| --- | --- | --- |
| Instruction count | Matrix tile and instruction dimensions | Per candidate/configuration |
| Instruction latency | Hardware latency profile, instruction dimensions, instruction datatype | Device/model + instruction configuration + datatype |
| Usable compute units | Hardware count and problem cap | Request or prepared context with an explicit cap |
| Iterations, tail and utilization | Problem dimensions, tiles, split and schedule choices | Resolved candidate for a given problem |
| Heuristics and memory terms | Model/profile plus their actual request/configuration/context dependencies | Only after tracing each formula |
| Ranked result | All evaluated candidates, policy and candidate-set context | Complete selection request, not a hardware-only cache |

For the last row, `origami.cpp:676–685` computes cache-hint availability over the
candidate set before evaluating candidates. A complete selection cache must not
drop that context just because a lower-level phase does not consume it.

###### 3. Eight combinations are a test matrix, not eight public APIs {#binding-matrix .pilot-step}

Let **H/C/P** stand for hardware, configuration and problem inputs. **S** means a
particular value is compiled into this experiment; **R** means supplied at runtime.
Each row specializes the *same formula*, rather than choosing a different model.

| H/C/P | What stays dynamic | Possible use, if dependencies permit |
| --- | --- | --- |
| RRR | All inputs | Generic library, calibration experiments, fallback |
| RRS | Hardware and configuration | A compiled fixed-problem study across hardware/configuration values |
| RSR | Hardware and problem | A fixed kernel configuration tested against profiles and requests |
| RSS | Hardware | A fixed configuration/problem study across profiles |
| SRR | Configuration and problem | A fixed hardware-profile implementation with a generic search |
| SRS | Configuration | A compiled hardware/problem fixture searching configurations |
| SSR | Problem | A compiled hardware/configuration pair processing changing problems |
| SSS | None in the modeled phase | A fully fixed fixture; compare against a runtime cached result |

This matrix is deliberately exhaustive for **three small reduced input groups**.
It is not a proposal to instantiate every full hardware × kernel × shape
combination. The reduced `Hardware` holds an instruction latency; `Config` holds
instruction count, overlap choice and conversion cost; `Problem` holds memory
cost, iterations, penalty and scale. Some are already-derived terms that cross
the real records above. Their names do not establish a production cache key.

A practical interface would bind individual facts or dependency-checked groups,
not freeze entire records indiscriminately. In C++17, policy types can return
constant floating-point values without using floating-point non-type template
arguments. The fixture uses that approach:

```cpp
template<class Value>
struct Runtime {
    static constexpr Value read(Value supplied) { return supplied; }
    static constexpr bool accepts(Value) { return true; }
};

struct StaticHardware {
    static constexpr Hardware read(Hardware) { return {10.0}; }
    static constexpr bool accepts(Hardware supplied) { return supplied.instruction_cycles == 10.0; }
};

struct StaticConfig {
    static constexpr Config read(Config) { return {8, true, 0.0}; }
    static constexpr bool accepts(Config supplied) {
        return supplied.instruction_count == 8 && supplied.overlap && supplied.conversion_cycles == 0.0;
    }
};

struct StaticProblem {
    static constexpr Problem read(Problem) { return {100.0, 4, 1.0, 1.0}; }
    static constexpr bool accepts(Problem supplied) {
        return supplied.memory_cycles == 100.0 && supplied.main_iterations == 4
               && supplied.tile_penalty == 1.0 && supplied.efficiency_scale == 1.0;
    }
};
```

The evaluator reads each input through its binding, then calls the same scalar
phase formula. The bitmask is a test convenience for enumerating combinations,
not a proposed end-user interface:

```cpp
template<class HardwareBinding, class ConfigBinding, class ProblemBinding>
struct Evaluator {
    static constexpr bool accepts(const Request& request) {
        return HardwareBinding::accepts(request.hardware) && ConfigBinding::accepts(request.config)
               && ProblemBinding::accepts(request.problem);
    }
    static constexpr double evaluate(const Request& request) {
        const auto hardware = HardwareBinding::read(request.hardware);
        const auto config = ConfigBinding::read(request.config);
        return phase(hardware.instruction_cycles * static_cast<double>(config.instruction_count),
                     config, ProblemBinding::read(request.problem));
    }
};

template<unsigned Mask>
using BindingMatrix = Evaluator<
    std::conditional_t<(Mask & 4) != 0, StaticHardware, Runtime<Hardware>>,
    std::conditional_t<(Mask & 2) != 0, StaticConfig, Runtime<Config>>,
    std::conditional_t<(Mask & 1) != 0, StaticProblem, Runtime<Problem>>>;
```

The formula itself is ordinary `constexpr` C++; it does not build expression
templates. Preserving its operation order keeps this comparison about binding
inputs rather than also changing floating-point arithmetic:

```cpp
constexpr double phase(double compute_cycles, Config config, Problem problem) {
    const double memory = problem.memory_cycles * static_cast<double>(problem.main_iterations);
    const double compute = compute_cycles * static_cast<double>(problem.main_iterations);
    const double effective = compute * problem.tile_penalty;
    double main = config.overlap ? std::max(memory, effective) : memory + effective;
    main *= problem.efficiency_scale;
    main += config.conversion_cycles * static_cast<double>(problem.main_iterations) * problem.tile_penalty;
    return main;
}
```

###### 4. A specialization must not silently accept different inputs {#binding-safety .pilot-step}

A compiled profile is a promise, not a hint. If a profile says instruction latency
is 10 but a caller supplies 20, ignoring the supplied value produces the wrong
answer. This example checks compatibility and falls back to the runtime evaluator:

```cpp
inline void validate(const Request& request) {
    for (double value : {request.hardware.instruction_cycles, request.config.conversion_cycles,
                         request.problem.memory_cycles, request.problem.tile_penalty,
                         request.problem.efficiency_scale}) {
        if (!std::isfinite(value) || value < 0.0) throw std::invalid_argument("invalid phase input");
    }
    if (!std::isfinite(BindingMatrix<0>::evaluate(request))) {
        throw std::invalid_argument("phase result overflows");
    }
}

template<class Specialized>
double checked_evaluate(const Request& request) {
    validate(request);
    return Specialized::accepts(request) ? Specialized::evaluate(request)
                                         : BindingMatrix<0>::evaluate(request);
}
```

Validation rejects negative or non-finite phase inputs and non-finite results.
It deliberately evaluates the generic phase to detect overflow, so this checked
entry point is **not** presented as a faster hot path. The benchmark below excludes
validation and compatibility checks; it tests only what remains after inputs have
been validated and an eligible binding chosen.

Production code could check stable facts once when constructing an immutable
prepared evaluator, then validate changing inputs at their boundary. That requires
owned values or a reliable lifetime/version scheme. The example's public structs
and unchecked methods are teaching aids, not a sealed validation interface.
Exact equality is appropriate for these fixture constants; real profile identity
also needs a model/calibration version and every compiled assumption. A device
marketing name alone is not a sufficient compatibility check.

###### 5. Give runtime preparation the same opportunity {#binding-preparation .pilot-step}

Suppose hardware latency and instruction count repeat, but problem terms change.
A runtime object can multiply those stable values once and retain the result.
It can also retain overlap and conversion information without encoding them in
C++ types:

```cpp
struct Prepared {
    Hardware hardware;
    Config config;
    Problem cached_problem;
    double compute_cycles;
    double cached_result;
};

inline Prepared prepare(const Request& request) {
    validate(request);
    const double compute = request.hardware.instruction_cycles
                           * static_cast<double>(request.config.instruction_count);
    return {request.hardware, request.config, request.problem, compute,
            phase(compute, request.config, request.problem)};
}

inline double evaluate_prepared(const Prepared& prepared, Problem problem) {
    return phase(prepared.compute_cycles, prepared.config, problem);
}
```

`evaluate_prepared` accepts a new problem, not a new hardware/configuration record.
This makes the intended reuse explicit: changing either bound record requires
another preparation. The object also retains one complete result for the case
where **all** phase inputs stay fixed. Reading that result is valid only for the
same problem and bound context; it cannot score a different candidate.

The cached-result baseline matters. Once every dependency is known, both a compiler
and ordinary runtime code can avoid evaluating a pure function again. Calling the
first “compile-time optimization” while denying the second a cache would bias the
comparison. During a real candidate search, a single cached scalar cannot replace
different candidate costs; a per-candidate result set needs its own keys and storage.

The C++ example checks all eight guarded variants and preparation over 1,296
requests. Changed hardware, overlap mode and memory cost exercise generic fallback.
It also checks rejection of negative, infinite and NaN instruction latency:

```text
binding_combinations=8 parity_requests=1296
changed hardware/config/problem: specialized requests fall back to runtime
prepared phase=400 cached result=400
```

These are bounded consistency checks against the same runtime formula, not an
independent proof of the original GEMM model. No production estimator is invoked.

###### 6. Measure the residual work, then account for what was excluded {#binding-measurement .pilot-step}

The saved run uses GCC 13.3.0 on an AMD EPYC 7513, pinned to one allowed logical
CPU. Each batch contains 256 requests, repeated 8,192 times per round; nine rounds
randomize variant order after warmup. Each variant is compiled in a separate
translation unit, without link-time optimization, so driver constants cannot
silently turn the generic implementation into a static one. Optimization within
each batch is allowed. Flags include `-O3 -ffp-contract=off`, without fast-math.

The **varying_problem** fixture fixes H/C but changes memory cost, iteration count,
penalty and scale. Only RRR, RSR, SRR, SSR and runtime preparation are eligible.
The **fixed_problem** fixture fixes all inputs and admits all ten implementations.
Every eligible batch checksum is compared with RRR before timing.

| Scenario | Binding (H/C/P) | Median ns/evaluation | Min–max ns/evaluation |
| --- | --- | ---: | ---: |
| varying_problem | RRR | 1.730 | 1.726–1.756 |
| varying_problem | RSR | 1.284 | 1.280–1.312 |
| varying_problem | SRR | 1.736 | 1.724–1.754 |
| varying_problem | SSR | 1.174 | 1.166–1.177 |
| varying_problem | prepared_runtime | 1.170 | 1.163–1.185 |
| fixed_problem | RRR | 1.738 | 1.730–1.750 |
| fixed_problem | RRS | 0.914 | 0.908–0.920 |
| fixed_problem | RSR | 1.285 | 1.278–1.295 |
| fixed_problem | RSS | 0.805 | 0.800–0.818 |
| fixed_problem | SRR | 1.729 | 1.718–1.738 |
| fixed_problem | SRS | 0.915 | 0.908–0.919 |
| fixed_problem | SSR | 1.175 | 1.166–1.186 |
| fixed_problem | SSS | 0.688 | 0.683–0.696 |
| fixed_problem | prepared_runtime | 1.181 | 1.164–1.432 |
| fixed_problem | cached_runtime | 0.688 | 0.685–0.695 |

| Variant | Object text bytes (`size`) | Median compile seconds (3 runs) |
| --- | ---: | ---: |
| RRR | 321 | 0.267 |
| RRS | 257 | 0.270 |
| RSR | 265 | 0.279 |
| RSS | 241 | 0.274 |
| SRR | 337 | 0.265 |
| SRS | 273 | 0.271 |
| SSR | 257 | 0.267 |
| SSS | 166 | 0.266 |
| prepared_runtime | 377 | 0.269 |
| cached_runtime | 158 | 0.259 |

For changing problems, compiling the hardware value alone offers no clear benefit
in this run. The combined H/C specialization and runtime preparation have nearly
the same median. With every input fixed, the fully static path and runtime cached
result also have nearly the same median. Thus the experiment supports a narrower
conclusion than “make everything a template”: avoid repeated work, then establish
whether compile-time information removes anything beyond runtime reuse.

There are important limits to those numbers:

- They time a synthetic steady-state phase and batch summation, **not Origami
  selection latency**, full GEMM estimation or GPU execution. The input cycles
  are invented model values; the nanoseconds are measured host execution time.
- Validation, binding checks, preparation, allocation and variant selection are
  outside the timed region. The result is a prevalidated hot-loop comparison, not
  total application cost. Small call/reduction overhead is included.
- Preparation reduces record loads as well as arithmetic. The fixture keeps H/C
  in every generic request, whereas a prepared evaluator shares them. A generic
  batch API with explicitly shared runtime H/C is another useful baseline.
- The machine is shared. Affinity is fixed, but clock frequency and competing
  workload are not controlled. Min–max values are observed spread, not confidence
  intervals; sub-nanosecond differences are not an architectural guarantee.
- `size` reports an object's text category, which includes read-only data and
  related sections, not only instructions. The three shuffled compilation runs
  include compiler startup and header parsing. These tiny objects do not establish
  full-library compile time or final linked binary size.

A smaller individual specialization can still increase the distributed binary
when shipped **alongside** a generic fallback and other variants. Measure the
actual selected set after linking. Do not multiply this fixture's percentages
across the whole model: lookup, context construction, ranking, bindings and
allocation may dominate the application.

For runtime preparation, let `P` be preparation plus initial compatibility cost,
`G` generic per-evaluation cost, and `E` prepared per-evaluation cost including
remaining guards. Reuse pays only when `P + N*E < N*G`. If `G > E`, that means
`N > P/(G-E)`. This run does not measure `P` or complete `E`, so it does not establish
a break-even reuse count. Add cache lookup, invalidation and memory cost when
comparing an actual caching design.

###### 7. Where deferred instantiation and expression templates belong {#binding-types .pilot-step}

The useful form of **deferred type instantiation** is to compose concrete model,
hardware-semantics and policy types where they are all visible during C++
compilation. Instantiate that combination there, rather than hiding each part
behind a separate runtime interface too early. This can expose constant choices
and calls to optimization; it does not guarantee a smaller or faster binary.

At runtime, a factory can choose among those already compiled combinations and
return a callable with owned prepared state. A function pointer or type-erased
value can keep that choice outside the candidate loop. It cannot instantiate a
new C++ type from a shape discovered during graph compilation. New machine code
then needs a just-in-time compiler or an external generated-code build, whose
latency, deployment and cache invalidation costs must be justified separately.

In Iglberger's intent-first framing, Strategy means replaceable evaluation
behavior. Templates, callables and type erasure are possible implementations;
inheritance is not the definition. An open set of owner-authored evaluator types
can coexist with a deliberately closed set of shipped specializations. A prepared
value is not a Command merely because someone retains it for later use.

Expression templates retain formula structure in C++ types. They may be worth
testing if that structure enables fusion, repeated-subexpression elimination or
several interpretations of one formula. None is required for the binding matrix
here: ordinary functions and constants already express it. A formula assembled
from runtime data needs a runtime representation or code generator instead.
The [staging walkthrough](design-walkthrough-staging-2026-10-03.html) separately
demonstrates sharing a formula between numeric and explanatory evaluation.

Further experiments remain open: group candidates by shared instruction traits;
batch runtime inputs to expose vectorization; retain a partially evaluated formula
for dynamic shapes; generate a small frequently used specialization set; or use
a JIT for repeatedly reused graphs. Each needs a generic comparator and a complete
cost accounting. None is selected by this small benchmark.

###### 8. What this unlocks, and the next adoption test {#binding-migration .pilot-step}

The proposed separation lets one model serve different consumers without eight
hand-copied implementations: a fully runtime experimenter, a graph compiler
retaining prepared terms, and a consumer building selected concrete combinations.
It makes the remaining dynamic inputs visible and gives an explicit fallback
when a compiled assumption no longer holds.

The next production-facing experiment is one dependency-checked compute term,
not a whole-model rewrite. Bind instruction dimensions, datatype and a versioned
latency profile; retain shape, usable-unit cap and launch-dependent terms as runtime
inputs. Compare generic evaluation, runtime preparation and a small specialization
set on representative selection requests. Include preparation, dispatch and
ranking; report selection identity as well as latency.

Before adoption, exercise profile changes, candidate-set changes, dynamic shapes,
split/tail boundaries, unsupported instructions, overflow and thread ownership.
Preserve existing result handling and selection policy. GPU kernel performance and
model accuracy require separate experiments. This walkthrough establishes a
comparison method and a bounded reuse result, not an approved architecture.

###### 9. Reproduce and inspect {#binding-reproduce .pilot-step}

The complete example, benchmark, saved raw CSV, environment metadata and source
hashes live in `archive/research-2026-10-03/walkthrough-binding/`. Rendering checks source
and raw-data hashes and recomputes timing summaries; it never reruns measurements
implicitly. To deliberately replace the saved measurement and rebuild:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/walkthrough-binding/benchmark_binding.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_report.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

The benchmark requires Linux CPU affinity, GCC, `taskset` and `size`; the examples
need only a C++17 compiler. Rendering requires Pandoc. A rerun can change the
interpretation, so review the prose against new results rather than treating saved
numbers as expected performance. Editable Excalidraw and inline SVG accompany
the narrative.

[Return to the design reading guide](design-walkthroughs-2026-10-03.html).


#### F5-cpp-5: A versioned cost-expression tape with interchangeable evaluators {#F5-cpp-5}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, offline-development, regression-testing, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-5) (historical text contains known errors).

**Proposal.** Author a typed expression graph in Python and serialize a versioned
operation set for batched C++ evaluation. Named roots may represent alternative
model detail. Compare a small interpreter, existing evaluators, and optional
generated code without assuming a custom interpreter should win.

**Evidence.** ExprTk documents control flow, arithmetic, user functions, and an
MIT license. SymEngine's inspected type system has no symbolic Mod type; this is
a representation limitation, not merely a missing LLVM visitor. A conversion to
`a - b * floor(a / b)` needs defined operand-domain and modulo semantics.
The saved evaluator benchmark confirms one 74-expression, five-million-iteration
run, including two TinyExpr failures. The original card's local timing/build
figures are unverified session measurements, not evidence for choosing an engine.

**Conditions and limits.** The proposed operation set extends the meeting's
examples; it is not a verbatim enumeration from the transcript. Define integer
versus real division, overflow, rounding, invalid inputs, callbacks, and resource
limits. Fidelity roots are alternative models until their relationship is
validated. A closed primitive set can still support owner-defined compositions;
opaque callbacks introduce an additional compatibility boundary.

**Experiment.** Encode one small combining layer, keeping cache estimates as
explicit inputs. Compare interpreter and generated results with C++, then benchmark
parse/build time and batched evaluation. Test negative and boundary operands for
modulo and division. Reproduce engine measurements before making a performance claim.

**Sources.** [ExprTk](https://github.com/ArashPartow/exprtk),
[Evaluator benchmark](https://github.com/ArashPartow/math-parser-benchmark-project),
[SymEngine LLVM evaluator](https://raw.githubusercontent.com/symengine/symengine/master/symengine/llvm_double.cpp),
[MLIR](https://arxiv.org/abs/2002.11054).

#### F5-cpp-6: An explicit binary boundary for independently released models {#F5-cpp-6}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, graph-compile, library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-6) (historical text contains known errors).

**Proposal.** If independently released model binaries become a requirement,
define a small versioned interface with batched prediction, capability discovery,
ownership, and failure semantics. A C function table is one implementation;
source-level templates and runtime-loaded plugins solve different deployment needs.

**Evidence.** PJRT and Vulkan provide versioned C-interface precedents. PJRT's
extension header order is `{struct_size, type, next}`; its inspected header does
not define the `GetPjrtApi` entry-point convention. LLVM's current inspected plugin
header is under `llvm/Plugins/PassPlugin.h` and passes C++ objects, so a version
number alone does not create a toolchain-independent C ABI. Vulkan's cited
initialization error concerns a deprecated offered interface version, not every
unusable plugin.

**Conditions and limits.** Struct sizes need explicit forward/backward rules;
allocators, lifetimes, exceptions, threading, and batch data layout need contracts.
A changing minor-version value is not a count of incompatible revisions.
Wasm is an exploratory isolation/portability option, with unmeasured Origami
overhead. Claims drawn only from unverified integration-guide wording are not
used as evidence of instability here.

**Experiment.** Wrap one built-in model as a separate implementation and test
version mismatch, optional fields, ownership, and model failure. Compare batched
calls with per-candidate dispatch. Only pursue Wasm after establishing a concrete
isolation or distribution requirement and measuring the appropriate runtime.

**Sources.** [PJRT C API](https://raw.githubusercontent.com/openxla/xla/main/xla/pjrt/c/pjrt_c_api.h),
[Vulkan loader/layer interface](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md),
[LLVM plugin header](https://github.com/llvm/llvm-project/blob/main/llvm/include/llvm/Plugins/PassPlugin.h).

#### F5-cpp-7: Declare fields once while keeping their semantics explicit {#F5-cpp-7}

*Underlying technique label from original run:* emerging | *Proposed uses:* library-build, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F5-cpp-7) (historical text contains known errors).

**Proposal.** Derive bindings, documentation, serialization, and selected
validation metadata from one declared field inventory. Mark intentional omissions
per consumer instead of assuming equality, hashing, and prediction all use the
same fields.

**Evidence.** Boost.Describe provides explicit member descriptions for current
C++; P2996 is a future-language reflection direction requiring a separate compiler
support decision. Origami uses C++17 and exposes manually maintained bindings.
The saved source check found 19 fields in `config_t::operator==`, with occupancy
omitted, and no C++ `kv_heads` field. The attention debug reference to `kv_heads`
is inside a block comment, so the verifier's speculative logging-build failure
is not retained as a finding.

**Conditions and limits.** Reflection cannot infer whether occupancy belongs in
kernel identity, a prediction key, or a serialized record. A Describe list can
itself omit fields; an independent aggregate field-count check is applicable only
when the type satisfies the reflection tool's requirements. Do not infer aggregate
status from a throwing validation method. Unverified compiler-version support
claims are not a migration plan.

**Experiment.** Inventory one record and derive a small set of bindings or field
documentation. Add explicit semantic policies for equality and cache keys, then
introduce a field and inspect which consumers update. Compare a C++17 description
library with schema-based generation before requiring a newer language standard.

**Sources.** [Boost.Describe](https://www.boost.org/doc/libs/latest/libs/describe/doc/html/describe.html),
[P2996R13](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2025/p2996r13.html),
[Clang language status](https://clang.llvm.org/cxx_status.html).

### F6-crossfield: Connections from other fields

**Cards.**

- [F6-crossfield-1](#F6-crossfield-1) Circuit-timing uncertainty as a model-analysis analogy
- [F6-crossfield-2](#F6-crossfield-2) Correct model residuals without replacing the analytical model
- [F6-crossfield-3](#F6-crossfield-3) Complete a sparse shape-by-candidate performance matrix
- [F6-crossfield-4](#F6-crossfield-4) Dimensionless regime coordinates and consistency checks
- [F6-crossfield-5](#F6-crossfield-5) Plan diagrams for reduction and model-change analysis
- [F6-crossfield-6](#F6-crossfield-6) Portfolio-style measurement and regression risk
- [F6-crossfield-7](#F6-crossfield-7) Metamorphic tests with explicit domains and expected sensitivities

#### F6-crossfield-1: Circuit-timing uncertainty as a model-analysis analogy {#F6-crossfield-1}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, offline-development, hardware-design, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-1) (historical text contains known errors).

**Proposal.** Borrow shared-source uncertainty and binding probabilities from
statistical static timing analysis, starting with Monte Carlo of the unchanged
model before implementing analytic propagation. Compare this with deterministic
enclosures and resource bounds.

**Evidence.** The DAC 2004 study includes industrial designs whose largest members
exceed two million gates, but chip A has only 3,042. Its 10,000-sample Monte Carlo
comparison examines one nominally critical endpoint among 47,048, not a complete
validation of every slack distribution. The saved evidence does not establish
the original claim about a customer's “100 man-years of CPU.” Deterministic
network calculus is a different bound-oriented framework; stochastic network
calculus also exists.

**Conditions and limits.** Circuit variation and GPU model error are different
sources of uncertainty. Shared coefficients, shared residuals, positivity, and
max-reduction order must be modeled consistently. A rough multiplier for the cost
of canonical-form evaluation is an estimate to measure, not a published Origami
result. Primary evidence for particular near-tie error claims remains limited.

**Experiment.** Perturb a few explicit bandwidth/cache/coefficient inputs and
measure win-frequency distributions under an agreed sampling model. Compare
canonical approximations with those samples and, separately, with GPU prediction
errors. Preserve deterministic invariants and report calibration failures instead
of interpreting every computed probability as confidence.

**Sources.** [Statistical timing](https://people.eecs.berkeley.edu/~alanmi/research/timing/papers/sta_ibm.pdf),
[Network calculus](https://leboudec.github.io/netcal/).

#### F6-crossfield-2: Correct model residuals without replacing the analytical model {#F6-crossfield-2}

*Underlying technique label from original run:* emerging | *Proposed uses:* runtime-selection, offline-development, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-2) (historical text contains known errors).

**Proposal.** Keep the analytical model and add a separately versioned statistical
correction using candidate-specific component features. Compare a simple scalar
calibration, a feature-based residual model, and an uncertainty model.

**Evidence.** NOAA's Model Output Statistics describes correcting systematic
numerical-weather-prediction biases. Gneiting and colleagues' EMOS variance is
`c + d * S^2`, where `S^2` is scalar ensemble variance. Replacing that spread with
a vector of internal Origami regressors is a proposed heteroscedastic extension,
not the published EMOS formula. Model-discrepancy literature also warns about
confounding physical parameters with statistical corrections.

**Conditions and limits.** A strictly increasing scalar correction shared by all
candidates preserves pure score ordering, although changing scale can affect
Origami's relative near-best grouping unless that policy is adjusted. Improving
ranking requires candidate-dependent information or a changed policy. Correlation,
out-of-domain behavior, and uncertainty calibration need held-out data. Numerical
weather results do not establish transfer to kernel selection.

**Experiment.** Compare unchanged Origami, common monotone calibration,
candidate-feature residual fitting, and joint coefficient fitting under identical
splits. Report ranking, final selection, absolute/compositional cost error, and
uncertainty coverage separately. Include feature extraction overhead and version
the correction with the model and profile that produced its inputs.

**Sources.** [NOAA MOS](https://vlab.noaa.gov/web/mdl/mos),
[Gneiting et al.](https://sites.stat.washington.edu/raftery/Research/PDF/gneiting2005.pdf),
[Kennedy–O'Hagan](https://doi.org/10.1111/1467-9868.00294)
(detailed formula verification was incomplete in the saved check).

#### F6-crossfield-3: Complete a sparse shape-by-candidate performance matrix {#F6-crossfield-3}

*Underlying technique label from original run:* emerging | *Proposed uses:* offline-development, library-build, runtime-selection, regression-testing

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-3) (historical text contains known errors).

**Proposal.** Store measured log-latencies for a fixed candidate vocabulary and
fit a low-rank residual around a comparably scaled Origami prediction. Mask
infeasible cells. Use features or active measurement to address new shapes and
new configurations.

**Evidence.** Algorithm-selection and recommender work provides matrix-completion
precedents. Fusi's 90%-missing experiment degrades only slightly and still beats
auto-sklearn; it does not establish universal superiority. Stern's expert-feature
model motivates a cold-start design but its fetched abstract does not report an
unseen-expert evaluation. Chandran's CUTLASS abstract reports a 64.2% relative
regret reduction, while detailed shape counts and absolute regrets come from the
body and earlier evidence run, not that abstract.

**Conditions and limits.** A new candidate can change the matrix vocabulary and
Origami's candidate-set context. Analytical cycles and measured time require a
defined conversion before subtracting them, including in log space. Measuring
only preferred candidates creates selection bias. Low rank and cross-architecture
transfer are hypotheses; rejection sentinels must never be fitted as timings.

**Experiment.** Start with a fully measured small matrix, hide entries under both
random and realistic acquisition patterns, and compare direct prediction,
residual completion, and simple nearest-neighbour methods. Hold out entire rows
and columns to test cold start. Measure regret versus acquisition cost, not only
matrix reconstruction error.

**Sources.** [Fusi et al.](https://arxiv.org/abs/1705.05355),
[Collaborative expert portfolios](https://www.microsoft.com/en-us/research/publication/collaborative-expert-portfolio-management/),
[ALORS](https://doi.org/10.1016/j.artint.2016.12.001),
[CUTLASS feature study](https://arxiv.org/abs/2609.35587).

#### F6-crossfield-4: Dimensionless regime coordinates and consistency checks {#F6-crossfield-4}

*Underlying technique label from original run:* speculative | *Proposed uses:* offline-development, regression-testing, library-build, hardware-design

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-4) (historical text contains known errors).

**Proposal.** Express workloads using exact discrete regimes plus dimensionless
continuous ratios: wave count/fill, K iterations, working set versus capacity,
and arithmetic intensity versus machine balance. Explore these coordinates for
sampling, transfer diagnostics, and dimensional-consistency tests.

**Evidence.** Buckingham Pi reduces an explicitly specified dimension matrix to
independent dimensionless groups; it does not choose the relevant variables.
Xie et al., Nature Communications 13:7562 (2022), demonstrates case-specific learned
groups. The reported inability of one group to exceed R² = 0.5 concerns the
3D-printing porosity case, not a general theorem. Noise tests span 0.5–4% depending
on the case. The original keyhole formula put temperature difference in the
wrong position; its incompletely verified formula is omitted here.

**Conditions and limits.** Include empirical coefficients with units and hidden
scale constants. `mem_clock_ratio` belongs to `architecture_constants`, not
`hardware_t`; the bandwidth-per-workgroup coefficient tuple also needs a units
audit. Treating counts as independent base dimensions changes the group's rank
and requires justification. Matching ratios is not proof of cross-architecture
equivalence when instruction behavior or schedule structure differs.

**Experiment.** Build an exact dimensional inventory, then test whether normalized
costs remain stable under transformations that preserve every modeled regime and
relevant quantity. Compare sampling in these coordinates with raw M/N/K sampling.
Retain counterexamples as evidence of missing variables or invalid invariants.

**Sources.** [Xie et al.](https://pmc.ncbi.nlm.nih.gov/articles/PMC9729234/),
[Buckingham](https://journals.aps.org/pr/abstract/10.1103/PhysRev.4.345),
[Roofline](https://doi.org/10.1145/1498765.1498785).

#### F6-crossfield-5: Plan diagrams for reduction and model-change analysis {#F6-crossfield-5}

*Underlying technique label from original run:* emerging | *Proposed uses:* library-build, regression-testing, runtime-selection, offline-development

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-5) (historical text contains known errors).

**Proposal.** Map sampled workload points to predicted and measured winners.
Study how fragmented the regions are, reduce the candidate set under a specified
sampled tolerance, and compare region changes between model revisions.

**Evidence.** The reduction reference is Harish D., Pooja N. Darera, and Jayant
R. Haritsa, *On the Production of Anorexic Plan Diagrams*, VLDB 2007. CostGreedy
is an approximation, not an exact minimum-set algorithm. Reddy and Haritsa note
that some query-optimization assumptions hold approximately for reduced diagrams
even when they fail for full diagrams. Their Q8/OptC reduction from 38 to 5 is
86%; the average reduction and average cost increase are separate statistics.

**Conditions and limits.** A tolerance on sampled model costs is neither a
global guarantee nor a hardware-regret guarantee. Rare shape regions can be
missed, and the model's candidate-set dependence means removing candidates may
change remaining scores. Tree disagreement explains a sampled representation;
it is not a proof that all changes are localized there.

**Experiment.** Generate predicted diagrams first, then measure a small set of
regions and boundary neighbours. Compare greedy reduction with simple top-k and
diversity baselines. Re-evaluate reduced requests and report coverage, reduction,
held-out regret, and sensitivity to sampling density and candidate enumeration.

**Sources.** [Plan diagrams](https://www.vldb.org/archives/website/2005/program/paper/fri/p1228-reddy.pdf),
[Anorexic diagrams](https://www.vldb.org/conf/2007/papers/research/p1081-d.pdf),
[Robust plan reduction](http://www.vldb.org/pvldb/vol1/1453976.pdf).

#### F6-crossfield-6: Portfolio-style measurement and regression risk {#F6-crossfield-6}

*Underlying technique label from original run:* speculative | *Proposed uses:* runtime-selection, graph-compile, regression-testing, offline-development, library-build

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-6) (historical text contains known errors).

**Proposal.** Choose a shortlist for complementary uncertainty and workload
coverage, combine a model prior with measurements, and use explicit tail-risk
criteria when assessing changes. Keep the interpretation in terms of model error
and workload variation rather than assuming randomized-solver runtimes transfer
directly to GEMM.

**Evidence.** Algorithm-portfolio and finance literature supplies analogies for
diversification and prior-plus-observation updates. A Black–Litterman-shaped
update using covariance of prediction errors is a generic linear-Gaussian
adaptation, not the financial model's original covariance meaning. DeMiguel's
result warns that estimation error can erase theoretical diversification gains;
its months-of-data conclusions are not numerical sample requirements for GPU shapes.

**Conditions and limits.** Covariance estimates over many candidates may be poor
with a small shape set. Simple diversity or uniform baselines are essential.
Observed runtime noise and uncertainty in the model mean must remain separate.
Use fractional quantile-boundary mass for weighted discrete CVaR. The original
Idzorek and portfolio details not independently confirmed stay in the audit as
leads, not validated Origami requirements.

**Experiment.** Compare truncation, simple diverse shortlists, and a covariance-based
policy on a measured subset. Use held-out workloads and perturb the estimated
covariance to expose fragility. Report best-in-shortlist regret, measurement cost,
and final selected-kernel regret; do not infer gains from diversity alone.

**Sources.** [Portfolio model-selection critique](https://ideas.repec.org/a/oup/rfinst/v22y2009i5p1915-1953.html),
[CVaR](https://sites.math.washington.edu/~rtr/papers/rtr179-CVaR1.pdf).

#### F6-crossfield-7: Metamorphic tests with explicit domains and expected sensitivities {#F6-crossfield-7}

*Underlying technique label from original run:* emerging | *Proposed uses:* regression-testing, offline-development, hardware-design

[Original card, sources, and verification history](archive/research-2026-10-03/research-audit.html#F6-crossfield-7) (historical text contains known errors).

**Proposal.** Test relations between related model evaluations, including units,
feasibility, bounded monotonicity, and expected sensitivity. Use the same justified
relations as optional constraints on a statistical correction model.

**Evidence.** Metamorphic testing offers relational checks where an exact answer
is unavailable. The TensorFlow Lattice tutorial reports a TFL1 test AUC of
0.85006, not 0.851. Its improvements are split-dependent; several variants do not
beat the DNN on validation AUC. This is not a general guarantee that constraints
improve prediction. The UW reading's title/author attribution is unverified and
is not used here. Origami's cache-capacity unit discrepancy appears in model and
test code, showing that nearby examples can repeat the same assumption.

**Conditions and limits.** More CUs or cache can change scheduling, and an M/N swap
can change layout, instructions, and memory behavior. Specify the fixed plan,
hardware semantics, and valid domain before asserting monotonicity or symmetry.
Uniform 1024× inflation can preserve monotonicity, so include threshold and
dimensional sensitivity checks. Reflection can enumerate fields, but cannot
derive these physical laws automatically.

**Experiment.** Start with a few relations justified from one model slice and
inject unit, sign, and missing-dependency defects. Compare detection with existing
baselines. Record valid-domain exclusions and investigate counterexamples before
adding per-shape exceptions. Evaluate constrained residual fitting separately on
held-out data rather than assuming the testing relations guarantee accuracy.

**Sources.** [TensorFlow Lattice example](https://www.tensorflow.org/lattice/tutorials/shape_constraints),
[Shape-constrained learning](https://jmlr.org/papers/v17/15-243.html).
The original audit keeps the unverified metamorphic-testing bibliography clearly
separate from these corrected claims.

## Cross-family combinations

All eight combinations are speculative Origami designs. This synthesis was
rewritten from the corrected reading versions, including their conditions and
limits, rather than from truncated original mechanisms. The complete reviewed
input is also saved as `archive/research-2026-10-03/reviewed-synthesis-input.md`.

### Bottleneck witnesses for attribution, correction, and architecture questions

**Cards.** [F2-staging-7](#F2-staging-7), [F3-criticalpath-1](#F3-criticalpath-1),
[F1-costmodels-3](#F1-costmodels-3), [F6-crossfield-2](#F6-crossfield-2).

**Mechanism.** Name actual resource-composition decisions and record winning
terms, alternatives, and margins. Use the same features to guide measured
intermediate injection, explain architecture what-ifs, and fit a candidate-specific
residual model. Preserve guards/clamps as such rather than calling them resources.

**Limits.** A model witness explains the model, not necessarily hardware. Counter
scope may not match an intermediate, and near-tied resources can swap with small
perturbations. Leis already used a factorial comparison; the proposed GPU grouping
and refit attribution are the new work. Residual features must be versioned.

**Experiment.** Instrument a few semantic sites without changing scores. For
measurable intermediates, compare original, injected, and refitted predictions
on held-out shapes, and record whether the explanation improves regression diagnosis.

### Multiple evaluation algebras with distinct semantic obligations

**Cards.** [F5-cpp-2](#F5-cpp-2), [F2-staging-1](#F2-staging-1),
[F4-uq-2](#F4-uq-2), [F2-staging-5](#F2-staging-5), [F6-crossfield-7](#F6-crossfield-7).

**Mechanism.** Use one evaluation interface for ordinary numbers, concrete branch
recording, statistical forms, and sound enclosures. A binding-time split belongs
to each analysis: counts may stay concrete for one fixed request but must vary or
be partitioned when certifying a box of shapes. Object-algebra combination is
supported by the cited work; extensible combinators need additional generic machinery.

**Limits.** Concrete/dual evaluation can follow primal branches, whereas symbolic
or uncertain branches need explicit alternatives. Statistical approximations need
covariance and positivity assumptions; certificates need sound arithmetic and
branch coverage. Shared sources do not imply automatic cancellation. A small
unvalidated affine-number implementation is not a certification tool.

**Experiment.** Port one cost slice, check ordinary-number parity, then add one
analysis at a time. Validate uncertainty against Monte Carlo and enclosures
against boundary cases, reporting inconclusive domains and overhead separately.

### An empirically ordered fidelity cascade

**Cards.** [F1-costmodels-2](#F1-costmodels-2), [F3-criticalpath-7](#F3-criticalpath-7),
[F4-uq-5](#F4-uq-5), [F4-uq-3](#F4-uq-3), [F3-criticalpath-3](#F3-criticalpath-3).

**Mechanism.** Compare estimation, an optional event-graph model, Formocast, and
measurement. Establish their supported domains, units, error, and cost before
ordering them. For a minimization policy, a candidate whose lower plausible cost
can beat the incumbent's upper plausible cost may need escalation, including
candidates already separated in the favorable direction. More expensive evaluation
does not automatically deserve precedence in reused results.

**Limits.** An event graph's period is not generally `max(RecMII, ResMII)`.
Estimation's cycles and Formocast's microseconds require an explicit scale
conversion, and the modes also differ in WGM handling. Empirical/conformal bands
do not establish certainty for one shape or survive adaptive selection automatically.
Only a validated, condition-matched measurement should supersede comparable older data.

**Experiment.** Build a small complete comparison dataset first. Compare uniform
and adaptive methods on held-out shapes, including unit conversion, model overhead,
rejected candidates, missed winners, and final GPU regret. Calibrate the final
decision procedure, not only each model in isolation.

### Prediction priors, exploratory measurements, and residual learning

**Cards.** [F1-costmodels-5](#F1-costmodels-5), [F4-uq-4](#F4-uq-4),
[F6-crossfield-3](#F6-crossfield-3), [F1-costmodels-4](#F1-costmodels-4),
[F1-costmodels-6](#F1-costmodels-6).

**Mechanism.** Use comparably scaled predictions as priors for measurement
allocation. Store losing as well as winning candidates, fit residuals where useful,
and compare coefficient fitting with learned re-ranking. Include independent
exploration so the model can discover its own blind spots.

**Limits.** A regression objective can be competitive; ranking loss is an option,
not a conclusion of the CUTLASS study. A monotone shared correction cannot reorder
pure scores, though it may alter threshold grouping. Sentinel values are not
measurements. A consumer's deployment state and available tuning logs must be
verified at a pinned revision.

**Experiment.** Replay a measured matrix under several budgets with top-k, random,
and adaptive acquisition. Hold out shapes and candidates, then compare regression,
ranking, and explicit regret objectives. Report data acquisition and feature costs
as well as final selection quality and compositional cost error where needed.

### Winner-region maps for testing, distillation, and shortlist reduction

**Cards.** [F6-crossfield-5](#F6-crossfield-5), [F2-staging-4](#F2-staging-4),
[F2-staging-6](#F2-staging-6), [F4-uq-7](#F4-uq-7),
[F4-uq-6](#F4-uq-6), [F1-costmodels-7](#F1-costmodels-7).

**Mechanism.** Build sampled predicted and measured winner maps, use their
boundaries for regression samples, and compare compressed selectors between
versions. Greedy plan reduction seeks a small shortlist under a sampled tolerance;
it does not guarantee the exactly smallest robust set.

**Limits.** Distilled boundaries can miss narrow regions. A sampled tolerance is
not a global certificate, and model-relative regret is not hardware regret.
Re-score after candidate removal because request context can change. Weighted
CVaR needs fractional mass at its quantile boundary; business weights must be explicit.

**Experiment.** Compare held-out boundary discovery, fallback rate, and measured
regret for simple top-k, diversity, and greedy reduction. Validate changes outside
the predicted changed regions as well, rather than assuming a tree diff is complete.

### Field metadata and typed results supporting relational tests

**Cards.** [F1-costmodels-1](#F1-costmodels-1), [F5-cpp-3](#F5-cpp-3),
[F5-cpp-7](#F5-cpp-7), [F6-crossfield-7](#F6-crossfield-7),
[F6-crossfield-4](#F6-crossfield-4).

**Mechanism.** Declare field inventories and units, then explicitly attach
supported validation and relational rules. Keep policy exclusion, model-domain
failure, and resource rejection separate. Generate repetitive bindings and test
cases from those declarations while preserving semantic policy decisions.

**Limits.** Reflection does not infer physical laws. Monotonicity and M/N symmetry
can fail when schedules, layouts, instructions, or contention change. State the
fixed plan and valid domain for each relation. The commented `kv_heads` reference
is not evidence of a logging-build failure. Changing exported types requires a
compatibility plan; a field list alone does not establish it.

**Experiment.** Derive one record's bindings and a few justified relational checks.
Inject unit and dependency errors and compare detection with current baselines.
Report unsupported domains instead of concealing them behind per-shape exceptions.

### Owner-authored models with interpreted and compiled implementations

**Cards.** [F5-cpp-4](#F5-cpp-4), [F5-cpp-5](#F5-cpp-5),
[F5-cpp-6](#F5-cpp-6), [F2-staging-2](#F2-staging-2),
[F2-staging-3](#F2-staging-3), [F3-criticalpath-6](#F3-criticalpath-6).

**Mechanism.** Define a versioned expression vocabulary and let model owners
provide compositions, with an interpreter for runtime structure and optional
generated C++ for fixed inputs. A binary plugin table is optional when independent
deployment warrants it. Use sound offline rewrites for proven equivalences.

**Limits.** Ryan's DSL remains unseen. Architecture names do not fix all runtime
hardware facts. The detailed DietCode split is a staging analogy, not newly
verified implementation guidance. An e-graph's failure to merge roots is
inconclusive. A C table needs ownership and version semantics; expression-tape
versioning and plugin versioning are related but separate contracts.

**Experiment.** Have a small external model produce the same validated request
and result semantics through interpreted and generated paths. Test unsupported
operations, modulo domains, version mismatch, parity, and total cost. Preserve
composable score semantics before extending to fused regions.

### Architecture what-ifs with sensitivity and contention models

**Cards.** [F3-criticalpath-5](#F3-criticalpath-5), [F4-uq-1](#F4-uq-1),
[F3-criticalpath-2](#F3-criticalpath-2), [F6-crossfield-4](#F6-crossfield-4),
[F3-criticalpath-1](#F3-criticalpath-1).

**Mechanism.** Report both a fixed-candidate counterfactual and a reselected result.
Use grouped conditional attribution to describe feasible candidate landscapes,
and a separately defined uncertainty distribution for hardware/model analysis.
Explore contention-aware durations and dimensionless regimes as model diagnostics.

**Limits.** Standard Sobol decompositions need independence or an appropriate
dependent-input extension. Candidate weights are not uncertainty by themselves.
Similarity coordinates diagnose extrapolation; they do not authorize trust in
hypothetical hardware. Use a bracketed solver only where its conditions hold,
and never assume plain fixed-point iteration converges.

**Experiment.** Validate against controlled changes and existing device pairs
before extrapolating to architectural redesign. Compare simple scaling with the
contention model, retaining counterexamples where re-selection or structural
changes dominate the answer.

## Cross-family tensions

### Where should learning enter?

Compare fitting analytical coefficients, learning residuals or re-rankers,
allocating measurements, and distilling decisions into tables. Hold data budgets
and splits constant. Each approach can be useful without displacing all others.

### Where should the model structure live?

Compare templated evaluation interfaces, a runtime expression tape, offline-only
representations, and instrumented ordinary C++. Measure authoring effort,
explainability, parity, and build/evaluation cost. Expression templates are an
implementation option, not the definition of the desired model abstraction.

### Which cost semantics does each consumer require?

Within-set ranking, cross-kernel composition, cross-backend comparison, and
calibrated wall time are different requirements. Fusion needs a coherent
composition rule, not universally an absolute-time prediction. Cost kinds should
express these distinctions rather than silently sharing one `double`.

### Where should uncertainty be represented?

Compare statistical propagation, deterministic enclosures, residual/conformal
wrappers, and Monte Carlo. Their outputs answer different questions. Decide using
calibration, soundness where claimed, runtime cost, and the consumer's loss.

### When should specialization occur?

Compare library-build specialization, graph-compilation preparation, cached
runtime evaluation, and generic interpretation. State which inputs are known at
each stage and include build cost, binary size, and reuse frequency in the comparison.

### How should average gain and rare loss be weighted?

Compare mean regret, explicitly weighted tails, worst observed loss, and mandatory
workload protection. A Sharpe analogy does not decide business priorities or make
variance an appropriate regression loss. Keep sample guarantees separate from
universal bounds.

### How should adaptive effort remain reproducible?

Compare a consumer-selected uniform effort level with an adaptive policy. Record
model/profile revisions, data and randomness, candidate context, stopping rules,
and calibration conditions. Adaptivity can be reproducible; it needs more explicit
state than a fixed evaluation path.

## Questions for the developers

1. Where is CPU selection time material? Measure cold/warm per-call and per-candidate
   cost in deployed consumers before choosing a specialization target.
2. What is current selection regret on measured executable candidates? Define the
   oracle, workload weights, and missing-data policy.
3. Which consumers compare scores across workloads, candidate sets, or models?
   Identify the required composition and unit contract.
4. What shape-by-kernel measurements exist, including losing candidates, failed
   compilation, timing repeats, and execution conditions?
5. What does Ryan's DSL represent, and which evaluation or transformation operations
   does it already support?
6. What are Formocast's supported domains, units, CPU costs, and measured ranking
   quality relative to estimation? How should their different WGM treatment align?
7. Is there a versioned distribution or weighted list of important workloads, with
   explicit regression tolerances?
8. Where did the empirical coefficients and tables come from, and can their fits
   and measurement conditions be reproduced?
9. Is candidate-set-dependent cache-hint context intended? How should candidate
   pruning or caching preserve it?
10. How are ranking-baseline changes assessed against GPU measurements, and should
    top-k coverage distinguish WGM-only variants from different base configurations?
11. How large is timing noise relative to candidate gaps, and how does it vary with
    clocks, thermal state, cache state, and concurrent work?
12. Which environment settings are used in production, and what justifies the
    near-best threshold and its subsequent tie-breaks?
13. Which customers need energy-per-result or power constraints, and what was
    learned from the earlier power/frequency modeling attempt?
14. Which external teams want to own models, and do they need source extensibility,
    independently released binaries, or a model-as-data format?
15. Do architecture users need fixed-schedule counterfactuals, re-selection over
    existing kernels, or modeling of new schedules and hardware structures?
16. What semantics and ownership should distinct attention and GEMM descriptions
    have while retaining one generic selection operation?

## Gaps in this study

- The saved WGM sweep and anecdotal evaluator pilot do not establish selection
  regret, a deployment CPU profile, or the payoff of any proposed design.
- Ryan's DSL remains unavailable; the examined Inductor snapshot lacks a pinned
  upstream revision, and Formocast's quality/domain comparison remains incomplete.
- Uncertainty guarantees need distributions, calibration data, and adaptive-selection
  validation; source-level theorem checks alone do not supply them.
- Per-architecture measurement of model intermediates and counter scope is unresolved.
- A shared benchmark protocol for clocks, warmup, repeats, cache state, and thermal
  conditions is missing.
- Energy/power modeling received little direct literature coverage.
- Multi-GPU communication, collective overlap, and communication fusion need dedicated work.
- Attention-specific tiling, softmax, and KV-cache costs remain underexplored.
- Stream-K and hybrid partition modeling lack a dedicated exploration.
- Concurrent kernels, CU partitioning, and shared-device contention are not characterized.
- Vendor and peer tuning/selection systems need deeper comparisons at pinned versions.
- New-architecture cold start and few-shot calibration lack direct validation.
- Calibration provenance, model review, and reproducible fitting need an ownership design.
- Model-author usability and external-team adoption have not been studied with users.
- Several cross-field proposals rely on limited checks or unavailable sources;
  the original audit preserves those leads without promoting them to verified facts.

## Method and reproducibility

- Original evidence run: `wf_45857152-cec`, with 104 saved agent results.
  Its verification stage contains 25 distinct claims with 3 verdicts each:
  75 verdicts, including 26 refutation votes. Eight claims received majority
  refutation and ten received at least one refutation. These counts describe votes,
  not 75 independent claims. The original exclusion rule was not preserved in
  these result files, so this report does not claim that every singly refuted
  assertion was excluded.
- Original idea run: `wf_c4f24152-8e0`, 97 results. Its combination input omitted
  correction bodies and truncated original mechanisms. The present synthesis was
  edited from the corrected cards, not reused as verified output.
- Reading sources: `archive/research-2026-10-03/reviewed-cards.md` and
  `archive/research-2026-10-03/reviewed-synthesis.md`. All 42 stable card IDs remain.
  Technique maturity labels come from the original run, not validated Origami use.
- Original JSON results remain unchanged. A manifest binds this correction pass
  to their hashes and records the archived evidence hashes.
- The historical audit preserves original content, including known errors.
  It is not a second set of current recommendations.
- Rebuild, verification, measurement scope, and environment limitations are
  documented in [the research README](archive/research-2026-10-03/README.md).
  Rendering verification checks normalized text presence, local links, and
  reproducible output; it does not prove literal character identity or source truth.
