---
title: "Origami: design boundaries and customization"
date: "2026-10-02"
lang: en
---

Origami estimates the cost of candidate GPU kernels and helps callers choose one.
Its most useful design boundary is between **describing a kernel, choosing its launch
plan, predicting the plan's cost, and ranking the results**. Making those stages
explicit would address several current defects and give future customization a
defined place to live. GEMM means general matrix-matrix multiplication. A compute
unit (CU) is a GPU execution resource; a workgroup is a group of threads scheduled
to perform part of the calculation.

This document extends the [original analysis](design-analysis-2026-10-01.html).
It contains an anti-pattern atlas, a customization inventory, a decision record for
`tag_invoke`, and an additive migration proposal. The recommendations and attached
interface sketches are proposals; they have not been integrated into Origami.
The [committee review](archive/design-review-2026-10-02.html) records independent review and
the resulting corrections.

The library discussion now also covers multi-criterion ranking, expression
templates, specialization, and Klaus Iglberger's modern C++ pattern framing.
This expansion postdates the committee review and is not covered by its closure.

The [future-design decision agenda](#future-design-decisions-and-open-questions)
also postdates that review. It separates provisional recommendations from questions
that require consumer requirements or experiments. The C++ sketch remains a near-term,
cycle-only interface experiment, not the final interface for general graph/model authoring.

The [45 before-and-after examples](design-examples-2026-10-02.html) make these
recommendations concrete. Their new probe also corrected the output-type finding
below: `None` converts to negative bytes, not zero.

Evidence was checked against source version
`413bdefb94ab43c65c944a345c7fdae123f53827`. The Origami tree and the two main consumer
files cited below are unchanged from the original analysis's source version.
The earlier SWC build and static-analysis results are inherited evidence, not new
test runs. Source references identify files, symbols, and approximate line locations;
some local file viewers do not navigate `#L` fragments.

## What kind of library is Origami?

**Worked design discussions (October 3):** the [connected reading guide](design-walkthroughs-2026-10-03.html)
now develops workload ownership, prediction outcomes, plan identity, staged
evaluation, and input binding through diagrams, current-code excerpts, and tested
C++17 alternatives.
These are design experiments, not changes to the production library.

Start with **a scoring function combined with a selection algorithm**. Imagine
choosing a shipping service: exclude services that cannot carry the package,
estimate delivery time for the remaining services, then apply preferences among
services with similar estimates. Origami performs that kind of selection for GPU
kernel configurations. The caller supplies the candidates; Origami estimates their
costs and derives scheduling choices that affect those costs.

In standard-library terms, the proposed structure resembles `std::transform` to
produce scored results, filtering to separate rejected candidates, and sorting or
selection to choose among successes. The substantial domain code lives inside
planning, validation, and prediction. A single `std::min_element` is sufficient
only when the policy defines an independent ordering and the caller needs one
winner. Origami's current preferences use groups derived from the candidate set.

A database query optimizer offers a further analogy: it separates the logical
workload (what to compute) from a physical plan (how to divide and schedule the
work). Origami applies that distinction to an existing set of kernel configurations;
it does not provide a general kernel generator.

An internal mental model is **a parameterized critical-path cost
model for GPU schedules**. Equations describe dependencies and overlap; ranking
compares the resulting candidate costs. This does not imply the current code has
an explicit general graph representation. For selection, measure the chosen
kernel's latency penalty relative to the best measured candidate, shortlist quality
and tuning avoided. Absolute prediction error remains useful but cannot substitute
for selection quality.

| Familiar library or abstraction | Useful correspondence | Where the analogy ends |
| --- | --- | --- |
| Standard algorithms (`std::sort`, `std::min_element`) | The final stage ranks caller-supplied candidates. A comparator or scoring function is a familiar customization style. | Origami also interprets hardware, predicts memory and compute costs, derives launch choices, and applies rejection rules. Sorting is only the final stage. |
| Blaze or Eigen | Both reason about matrix operations, shapes, layouts, and hardware-sensitive execution choices. | Blaze and Eigen offer matrix containers and expressions that compute results. Origami's principal output is a prediction or selected configuration; it does not evaluate the user's matrix expression. |
| FFTW's planner | Both select an execution approach using a performance model or planning process. | FFTW also supplies execution and can measure candidate plans during planning. Origami's ranking path consumes existing configurations and estimates their costs. |
| LLVM cost models | Both use target information to estimate the relative cost of execution choices. | Origami works with kernel-level workload and launch descriptions, rather than compiler intermediate instructions. |
| Database query optimizer | Workload → candidate plans → cost estimates → selection, informed by statistics or calibration. | Origami has a narrower workload domain and does not perform a general search over arbitrary programs. |

The useful C++ design question is which parts can use standard algorithms and
which behaviors need to be replaceable. Analytical GEMM, attention, and Formocast
can supply different prediction implementations. Formocast simulates TensileLite
execution in more detail; its extra state belongs with that implementation.

### Multi-criterion ranking and standard algorithms

Having many inputs to a prediction differs from optimizing several independent
objectives. Origami mostly combines hardware and kernel properties into one latency
estimate, then applies preferences among candidates with similar estimates.
The phrase “N-dimensional sorting” can describe several different requirements:

| Requirement | Example | Suitable mechanism |
| --- | --- | --- |
| Lexicographic ordering: fields have a fixed priority | Lowest latency; on equal latency, lowest workspace; then ID | `std::sort` or `std::stable_sort` with a tuple key |
| Combined score: a policy reduces objectives to one value | A specified trade-off between latency and energy | Calculate a scalar score with explicit units and weights, then sort |
| Staged preferences: a group qualifies for another criterion | Within 5% of the fastest, prefer another property | Identify the qualifying group, then reorder that group |
| Pareto ranking: preserve competing trade-offs | A faster candidate uses more memory, so neither dominates | Compute nondominated fronts, then apply a policy to select among them |

Ordinary multi-key sorting needs no additional library. This C++17 example sorts
by increasing latency, workspace, and ID, like SQL's
`ORDER BY latency, workspace, id`. It illustrates an exact ordering, not a
replacement for Origami's current ranking policy. Latencies must already be finite
and nonnegative, and IDs unique within the request.

```cpp
#include <algorithm>
#include <cstddef>
#include <tuple>
#include <vector>

struct scored_candidate {
    double latency_cycles;
    std::size_t workspace_bytes;
    std::size_t id;
};

void sort_candidates(std::vector<scored_candidate>& candidates) {
    const auto key = [](const scored_candidate& candidate) {
        return std::tie(candidate.latency_cycles,
                        candidate.workspace_bytes,
                        candidate.id);
    };

    std::sort(candidates.begin(), candidates.end(),
              [&](const auto& left, const auto& right) {
                  return key(left) < key(right);
              });
}
```

A tuple supports any fixed number of fields, including fields with different types.
For a runtime-sized sequence of comparable coordinates, use
`std::lexicographical_compare`. Use an explicit comparator for mixed ascending and
descending directions. Compute expensive prediction and preference quantities
before sorting rather than inside each comparison. With `count` candidates and
`dimensions` constant-time field comparisons per key, `std::sort` takes
`O(count log(count) * dimensions)` comparison work in the worst case.

Repeated `std::stable_sort` calls can also implement lexicographic ordering: sort
the least significant field first and the most significant field last. Stability
preserves earlier ordering only among elements that the later comparator treats
as equivalent. Consequently, changing the order of passes changes the policy.

In current [rank_configs](../src/origami/origami.cpp#L660), the stages are:

1. Predict latency and separate rejected candidates, with the legacy all-rejected
   fallback described in A3.
2. Stable-sort by latency and identify the leading group close to the best latency.
3. Reorder that group by arithmetic intensity, an estimate of computation relative
   to memory traffic.
4. Within its leading group of similar intensity, apply tile-shape preferences
   and then a final tile-shape/occupancy ordering.

This is staged selection. An exact tuple beginning with latency would change its
meaning because the current policy can prefer a slightly slower prediction.
The last tile sort also establishes priority over the preceding dimension-based
sort wherever its comparator distinguishes candidates; pass order needs to be
captured when documenting or replacing the policy.

Every sorting comparator must establish a strict weak ordering: comparisons and
the resulting equivalence groups must be consistent and transitive. Pairwise
“within 5% means equal” does not satisfy that requirement. For example, 100 is close
to 104 and 104 is close to 108, but 100 is not close to 108. Define a group relative
to the global best value, then sort that group using an exact comparator. Reject
non-finite scores before comparison. The proposed ranking experiment later in this
document specifies its own anchored grouping rule.

For an additional library, [Boost.MultiIndex composite keys][boost-composite]
support maintained indices over multiple fields. That is useful when callers need
several persistent lookup/orderings over one collection. For a one-time ranking,
the standard algorithms are enough. [Pagmo's multiobjective utilities][pagmo-multi]
provide nondominated sorting if preserving latency/memory/energy trade-offs becomes
a requirement. Pareto dominance is not a valid `std::sort` comparator: it leaves
incomparable pairs whose incomparability need not be transitive. Neither library
removes the need to define selection semantics, and neither has been evaluated as
an Origami dependency here.

### Patterns describe the intended separation

This proposal follows Klaus Iglberger's framing in *C++ Software Design*: choose a
pattern for the design dependency it separates, then choose its implementation.
His examples name [Strategy as isolating how things are done][igl-strategy] and
[Command as isolating what things are done][igl-command]. Guideline 23 explicitly
prefers [value-based implementations of Strategy and Command][igl-values]. A
pattern name therefore does not prescribe a public inheritance hierarchy or
runtime virtual dispatch.

| Pattern intent | Possible Origami use | Modern C++ implementation choices |
| --- | --- | --- |
| Strategy: vary how a defined task is performed | Predict a fixed plan analytically or through simulation; replace a ranking policy | Function object or lambda passed as a template parameter; an owning callable wrapper when runtime interchangeability is needed |
| Command: isolate what operation a caller asks another component to perform | An experiment runner invokes “predict this request,” “measure this kernel,” or “save these results” | Callable values capturing their arguments; a command interface only when the required operations justify one |
| Visitor: add operations over an enumerated set of alternatives | Validate or explain a deliberately closed set of workload descriptions | `std::variant` and `std::visit`, as in Iglberger's [variant example][igl-visitor] |

Queuing, replay, and undo are possible Command use cases; delayed execution is not
its defining requirement. Likewise, using `std::function` does not by itself make
something a Strategy or a Command. A callable replacing the prediction algorithm
serves Strategy intent; a callable representing an action for an experiment runner
serves Command intent. The current selection path primarily needs the former.

The standard-library comparator is a familiar example of Strategy intent: sorting
delegates its ordering decision to a caller-supplied behavior. Extracting prediction
behind a callable follows the same idea. The analytical core can depend on a small
prediction interface while concrete models depend on and satisfy that interface.
Named backend adapters similarly isolate conversion from selection.

### Which sets should be open or closed?

**Visual/code pilot (October 3):** [Attention without a GEMM-shaped boundary](design-walkthrough-attention-2026-10-03.html)
works through this question with a before/after diagram, excerpts from the current
code, and a runnable C++17 alternative. It distinguishes demonstrated extension
properties from untested model and performance claims; it is not a production
refactor or a selected architecture.

“Open” means an independently defined implementation can participate without
editing a central enumeration or dispatch function. This question must name the
set under discussion. It is separate from Strategy versus Command; either intent
can be implemented with an enumerated set or with extensible callable types.

Today, [types.hpp](../include/origami/types.hpp#L211) defines the workload/model and
prediction-mode enums, while `backend_params_t` enumerates backend parameter types
in a `std::variant`. The public selection path accepts these library-defined
records. A caller can supply arbitrarily many configurations, but those are values
within the existing vocabulary. A new modeled workload generally requires core
changes, and an enum entry alone does not establish model support.

| Set | Proposed extension choice | Consequence |
| --- | --- | --- |
| Workload descriptions and validated launch plans | Start with explicitly supported alternatives | Adding a workload requires defining its meaning, validation, and predictor capabilities |
| Predictor and ranking implementations | Permit new implementations of defined operations where use cases justify it | A new GEMM predictor can reuse existing request/result types without a new central model enum |
| Consumer kernel types | Accept through named adapters into supported descriptions | A backend keeps its own types and ownership; conversion must preserve executable semantics |
| Calibration values | Extend through validated, versioned data | New coefficients or instruction semantics still require a model that understands them |

For a fixed set of workload types with growing validation or reporting operations,
`std::variant` plus visitors is a plausible choice. For growing predictor types
with a stable `predict` operation, templates or type erasure are a plausible choice.
Type erasure hides each concrete implementation behind a common callable or value
interface. Iglberger's [owning type-erasure example][igl-erasure] shows how this can
accept independent concrete types without requiring them to inherit from a public
base class. Its implementation still uses inheritance internally.

The proposed boundary is therefore a defined data vocabulary with replaceable
behaviors. An open set of predictors does not imply that every predictor understands
every workload. Capability checks, units, rejection rules, and ownership remain
part of the common interface. These are recommendations for Origami, not claims
that Iglberger evaluated this library.

### Expression templates and deferred evaluation

The [staged-evaluation walkthrough](design-walkthrough-staging-2026-10-03.html)
tests one current phase formula with numeric and explanatory evaluators. It
separates preparing runtime values from instantiating types or generating code.

Expression templates preserve the structure of an expression in C++ types until
evaluation. In an Eigen-like expression such as `output = first + second * scale`,
they can enable one evaluation loop without intermediate arrays. Origami receives
kernel descriptions and predicts costs; it does not evaluate the caller's matrix
expression. The current ranking path supplies no demonstrated need for that kind
of expression machinery.

There are possible future uses: a composable formula language could evaluate,
explain, or differentiate the same cost expression; batched formula evaluation
could fuse work across candidates; a description of fused matrix operations could
retain structure needed for prediction. Each needs a concrete consumer and a
measurable benefit. If formula structure arrives at runtime, an ordinary expression
tree can be more appropriate than encoding the structure in template types.

Use a small fused compute-and-communication workload to test whether a separate
model-authoring interface is necessary. What must callers describe: an equation,
a dependency graph, or a schedule with explicit resource constraints? Compare
an ordinary model object, an explicit graph representation and, if structure is
known during C++ compilation, a template-based alternative. Evaluate expressiveness,
evaluation cost and diagnostics before choosing a domain-specific language (DSL).
The optimized GEMM path can remain available while that interface is evaluated.

Deferring expression evaluation and selecting a concrete template instantiation
are different mechanisms. A lambda or model object can already preserve the type
information needed for optimization without introducing an expression-template
framework.

### Specialize where the necessary information is available

When a caller's compilation knows the predictor and ranking-policy types, a
templated selection operation can inline their calls and propagate constants.
Architecture traits can expose facts that are truly known at compile time. Partial
evaluation means doing or simplifying the work for those known inputs while
leaving the remaining inputs dynamic.

Iglberger's type-erasure example provides a useful middle ground. Its constructor
combines a concrete object and a concrete Strategy, instantiating a model for that
pair at the call site. It then exposes an ordinary value interface. An analogous
Origami factory could combine an architecture implementation and a predictor before
erasing their types. The compiler can optimize inside that concrete model while
the surrounding selection code uses one common interface. Inlining through the
erased call is not guaranteed, and any ownership/allocation cost must be measured.

| Information becomes available | Available technique | Limit |
| --- | --- | --- |
| During compilation of a consumer or factory | Instantiate a concrete predictor/policy combination; propagate compile-time facts | Repeated combinations can increase build time and binary size |
| At link time with implementation visibility | Link-time optimization may inline or remove dispatch and unused code | Results depend on the build and compiler; a gain is not guaranteed |
| At runtime after device discovery | Dispatch once to an already compiled specialization, or use hardware data | Ordinary C++ cannot instantiate a template from a runtime value |
| At runtime after workload and candidate set are known | Prepare an evaluator and precompute shared quantities | Preserve candidate-set context, including cache-hint availability |

If runtime inputs must generate new machine code, that requires a just-in-time
compiler or another runtime code-generation system. Expression templates alone
do not provide it. The first useful experiment would specialize a few major
algorithm choices and measure CPU selection time, compile time, and binary size.
Encoding every tile, datatype, architecture, and policy combination in templates
can create more code than the dispatch it removes.

These techniques optimize the CPU binary that predicts and selects kernels.
Improving a GPU kernel's generated binary requires the kernel compiler or generator
to participate. No specialization or expression-template performance gain has been
measured in this follow-up.

**Measured follow-on (October 3):** the
[input-binding walkthrough](design-walkthrough-binding-2026-10-03.html) compares
eight compile/runtime combinations on a reduced host phase, with runtime preparation
and cached-result baselines. Preparation matches hardware/configuration specialization
on its changing-problem fixture. The walkthrough includes exact current-code
dependencies, guarded fallback, source-hashed measurements and build/object-size
trade-offs. It does not establish a full-model or GPU speedup.

For a graph-compiler consumer, host-library runtime can occur during graph
compilation. Which inputs are fixed at that point, and how many evaluations reuse
them? Measure preparation and graph-compilation/tuning costs separately from
steady-state GPU latency. JIT-known values do not automatically become C++ template
arguments in an already compiled library. This is a design scenario, not a claim
that a particular integration or specialization has been verified here.

[boost-composite]: https://www.boost.org/doc/libs/latest/libs/multi_index/doc/tutorial/key_extraction.html#composite_keys
[pagmo-multi]: https://esa.github.io/pagmo2/docs/cpp/utils/multi_objective.html
[igl-strategy]: https://github.com/igl42/cpp_software_design/blob/1f2fe526c9a65c508b418be436a1e645cbafc5ed/G19_Strategy.cpp
[igl-command]: https://github.com/igl42/cpp_software_design/blob/1f2fe526c9a65c508b418be436a1e645cbafc5ed/G21_Command.cpp
[igl-values]: https://github.com/igl42/cpp_software_design/blob/1f2fe526c9a65c508b418be436a1e645cbafc5ed/G23_Strategy.cpp
[igl-visitor]: https://github.com/igl42/cpp_software_design/blob/1f2fe526c9a65c508b418be436a1e645cbafc5ed/G17_Variant.cpp
[igl-erasure]: https://github.com/igl42/cpp_software_design/blob/1f2fe526c9a65c508b418be436a1e645cbafc5ed/G32_Type_Erasure.cpp

## The architectural dependency that matters most

Today, GEMM context construction calls launch selection, and analytical launch
selection calls total-latency prediction using the same configuration. This creates
a potential recursive path, while the proposed split is not passed into prediction.
The loop also assigns its best split unconditionally. If those calls return, the
loop selects the last permitted split rather than comparing distinct plans.

The relevant paths are `gemm::context_t` in
[gemm.cpp](../src/origami/gemm.cpp#L51), `grid_analytical` in
[streamk.cpp](../src/origami/streamk.cpp#L286), and the analytical dispatch in
`streamk::select_grid_size` in that file. The source establishes these defects; no new runtime
reproduction of recursion was performed for this follow-up.

<figure>
<svg viewBox="0 0 920 242" role="img" aria-labelledby="flow-title flow-desc" xmlns="http://www.w3.org/2000/svg">
<title id="flow-title">Proposed separation of launch choice and prediction</title>
<desc id="flow-desc">Adapters produce descriptions, validation produces a request, a planner proposes explicit launch plans, and a predictor scores each plan before ranking. Prediction never calls the planner.</desc>
<defs><marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M 0 0 L 10 5 L 0 10 z" fill="#475569"/></marker></defs>
<g fill="#e1f4f5" stroke="#087f8c" stroke-width="2"><rect x="10" y="35" width="190" height="94" rx="10"/><rect x="244" y="35" width="190" height="94" rx="10"/><rect x="478" y="35" width="190" height="94" rx="10"/><rect x="712" y="35" width="198" height="94" rx="10"/></g>
<g fill="#172b3a" font-family="system-ui,sans-serif" font-size="18" text-anchor="middle"><text x="105" y="73">Adapt and validate</text><text x="105" y="102" font-size="14">workload + kernel + profile</text><text x="339" y="73">Propose launch plans</text><text x="339" y="102" font-size="14">grid, split, reduction</text><text x="573" y="73">Predict each plan</text><text x="573" y="102" font-size="14">cost or rejection reason</text><text x="811" y="73">Rank candidates</text><text x="811" y="102" font-size="14">ID + chosen plan + status</text></g>
<g stroke="#475569" stroke-width="2" marker-end="url(#arrow)"><path d="M 201 82 H 240"/><path d="M 435 82 H 474"/><path d="M 669 82 H 708"/></g>
<text x="460" y="177" text-anchor="middle" font-family="system-ui,sans-serif" font-size="17" fill="#172b3a">Predictor input includes the plan being evaluated.</text>
<text x="460" y="207" text-anchor="middle" font-family="system-ui,sans-serif" font-size="16" fill="#475569">Prediction does not rediscover the grid or invoke launch selection.</text>
</svg>
<figcaption>Figure 1. Proposed ownership of the planning decision. The caller receives the plan as well as the candidate identity.</figcaption>
</figure>

Splitting divides a tile's work along the multiplication's K dimension among
workgroups; their partial results may then need to be combined. For a small example,
a planner might propose split 1 and split 2 for candidate 17.
The predictor receives two distinct plans and returns 120 and 95 cycles. Ranking
returns candidate 17 with split 2 and 95 cycles. These are invented numbers to
illustrate the proposed interface, not Origami outputs. The
[worked example in the original report](design-analysis-2026-10-01.html#today)
contains the previously verified predictions for real current inputs.

## Anti-pattern atlas

“Confirmed” below means the described source behavior was checked. “Design risk”
means the coupling exists but a resulting production failure has not been shown.
“Suspected defect” identifies a mismatch that still needs a focused behavioral test.
The names describe recurring design problems, not a judgment about every use of a
large struct, singleton, or public member.

### A1. One record serves too many roles

**Evidence — confirmed structure; design risk.** `config_t` in
[types.hpp](../include/origami/types.hpp#L527) combines kernel tile geometry,
occupancy, workspace limits, launch policy, predictor mode, backend parameters,
and caller index. `problem_t` also puts attention query heads beside GEMM fields.

**Implication.** Adding a predictor or scheduling policy affects a record used by
consumers and Python bindings. Default construction permits combinations that have
no meaningful interpretation, such as simulation with missing backend parameters.

**Replacement and migration point.** Introduce separate workload, kernel,
execution-budget, launch-plan, and model-options records behind a conversion from
the existing structs. Keep backend simulation parameters with the simulation
adapter. Small aggregate records remain appropriate; mandatory getters for every
scalar would not solve this problem.

### A2. Raw numbers hide units and valid domains

**Evidence — confirmed boundary gap; suspected attention defect.**
`config_t::is_valid()` exists, but `rank_configs` does not call it. Assertions inside
model functions disappear in release builds. The prior analyzer found four possible
zero-divisor paths in Stream-K. In [hardware.cpp](../src/origami/hardware.cpp#L140),
`L2_capacity` receives HIP's byte-valued cache size; attention multiplies that value
by 1024 at [attention.cpp](../src/origami/attention.cpp#L367) and line 536 before
passing it to a byte-valued parameter.

**Implication.** Callers can reach arithmetic with invalid dimensions. Hidden unit
conversions can alter cache-fit predictions by orders of magnitude. The actual
effect of the attention discrepancy on ranking still needs measurement.

**Replacement and migration point.** Validate once before arithmetic. Normalize CU
budgets and sentinel values there. Use explicit `bytes`, `cycles`, and element counts
at the boundaries, with checked multiplication for sizes. Define zero-size behavior
per operation: an empty GEMM can be a valid library-level no-op even if a particular
predictor declines to model it. Do not impose a blanket positive-dimension rule on
all future workloads.

### A3. A numeric score carries an error

The [prediction-outcomes walkthrough](design-walkthrough-outcomes-2026-10-03.html)
traces capacity checks and policy exclusions into the shared numeric sentinel,
then demonstrates an alternative that preserves their different meanings.

**Evidence — confirmed.** [origami.cpp](../src/origami/origami.cpp#L624) uses maximum
`double` for rejected candidates; `rank_configs` returns those candidates if all
were rejected. `prediction_result_t` has only a score and copied configuration.

**Implication.** The result cannot explain whether a candidate was modeled, was
unsupported, or was returned through fallback. A caller may treat a fallback as a
positive feasibility statement. The current comment calling such kernels “usable”
does not establish their executability.

**Replacement and migration point.** Add a result API with separate scored and
rejected outcomes. Keep request errors, unsupported model domains, resource
rejections, and numerical failures distinct. Fallback belongs to the consumer,
which can check actual executable-kernel constraints. A legacy wrapper may retain
the old fallback behavior while making that compatibility choice explicit.

### A4. Equality has an unstated purpose

**Evidence — confirmed.** `config_t::operator==` and `hash()` omit occupancy,
grid-selection policy, and workspace fields that affect modeling
([types.hpp](../include/origami/types.hpp#L610)). They also omit the caller index.

**Implication.** Equal configurations can produce different model outcomes. This
is a risk for future memoization or deduplication, not evidence that a current cache
has returned the wrong result. Excluding an identity field can be intentional.

**Replacement and migration point.** Define three separate concepts: caller identity,
kernel-description equality, and a complete prediction-cache key. A cache key must
also include workload, hardware/profile revision, explicit launch plan, model
revision, applicable model options, and candidate-set-derived context such as
non-temporal cache-hint availability. Caching only set-independent raw latency
would be a different, narrower operation. Do not silently redefine existing equality
without checking its consumers.

### A5. Planning and prediction own the same decision

The [plan-identity walkthrough](design-walkthrough-plans-2026-10-03.html) uses the
GEMM workgroup-mapping path to distinguish fixed evaluation from automatic
planning, including the different behavior of estimation and simulation.

**Evidence — confirmed source defect.** The analytical grid loop described in
Figure 1 predicts the unchanged configuration, can re-enter planning, and overwrites
its running best unconditionally.

**Implication.** It is difficult to test whether a proposed grid wins because the
predictor does not receive that grid as an explicit input.

**Replacement and migration point.** Add an internal “predict this fixed plan”
operation first. Move plan search above it and return the selected plan with the
score. Only after this boundary works should alternate planning policies be exposed.

### A6. Process state is an implicit argument

**Evidence — confirmed coupling; design risk.**
`runtime_options::get()` returns mutable shared settings in
[types.hpp](../include/origami/types.hpp#L338).
[types.cpp](../src/origami/types.cpp#L19) reads environment variables, and
[heuristics.cpp](../src/origami/heuristics.cpp#L258) provides a singleton database.
Context construction and ranking read those settings internally.

**Implication.** Reproducing a ranking requires more than the explicit call
arguments. Independent experiments in one process cannot choose settings solely
through the ranking call. This audit does not establish a data race; mutation and
synchronization need a separate concurrency check.

**Replacement and migration point.** Construct an immutable selection session from
explicit options and a profile snapshot. Parse environment settings once in the
legacy entry point. Keep logging an observer of decisions, not a source of them.

### A7. Parallel representations drift

**Evidence — confirmed omissions.** C++ exposes fields missing from
[bindings.cpp](../python/src/origami/bindings.cpp#L162), including `stream_k`,
`target`, `index`, and `cache_hints_d`. Python's attention selector stores
`kv_heads` but cannot transfer it into the current C++ problem type
([selector.py](../python/src/origami/selector.py#L481)). The rocRoller
[adapter](../../../projects/hipblaslt/library/src/amd_detail/rocblaslt/src/rocroller/solution_selection.cpp#L224)
sets A/B and instruction types but leaves C/D at `None`.

**Implication.** The same conceptual request can mean different things in each
language or backend. D's absence produces `-0.125` bytes per element because the
invalid bit count is `-1`. This can corrupt output-cost arithmetic and conversions;
the downstream behavior needs a consumer test. C's absence has a different consequence
because the implementation does not read it for that cost.

**Replacement and migration point.** Give each backend a named conversion with
field-completeness tests. Add Python round-trip coverage for the supported public
records. Give attention its own representable workload and explicitly reject
unsupported grouped-query cases. Generate bindings only where generation removes
real duplication without concealing semantics.

### A8. Calibration patches cannot represent “not supplied”

**Evidence — confirmed.** `heuristic_params_t::merge_with` promises sparse overrides
but copies all fields ([heuristics.cpp](../src/origami/heuristics.cpp#L154)). Lookup
sorts matches by specificity, without an explicit secondary ordering for equal
specificity (line 359). Architecture-specific calibration also lives in compiled
tables, including the `gfx950_cms_kernels` array.

**Implication.** A specific rule can reset an unrelated earlier value. Matching
rules with equal specificity do not have a documented conflict policy. Reproducing
a tuned model requires recording which rules and constants were used.

**Replacement and migration point.** Use optional fields in a patch record and
immutable resolved profiles. Define equal-priority conflicts explicitly. Separate
physical architecture facts from empirical coefficients. Compiled defaults can
remain; an external profile loader is useful only with version and domain checks.

### A9. Candidate identity relies on vector position

**Evidence — confirmed coupling; design risk.** TensileLite keeps
`solution_list` and `origami_config_list` in parallel and uses the returned config
index to recover a solution. See
[PredictionLibrary.hpp](../../../projects/hipblaslt/tensilelite/include/Tensile/PredictionLibrary.hpp#L55)
and its [serialization adapter](../../../projects/hipblaslt/tensilelite/include/Tensile/Serialization/PredictionLibrary.hpp#L75).

**Implication.** Filtering or reordering must preserve the correspondence. No
incorrect solution recovery was reproduced in this audit.

**Replacement and migration point.** Carry an opaque `candidate_id` that is unique
within a request. Return it unchanged with the selected plan. The adapter owns the
ID-to-solution mapping and the solution lifetime; the analytical core never owns a
backend pointer. A candidate can have multiple proposed plans without gaining
multiple identities.

### A10. Public fields imply more support than the implementation provides

**Evidence — confirmed surface; design risk.** The original scan counted 76 C++
export annotations and 67 Python names. `target` and `grvw_a/b` are represented but
not read by model implementation sources; `prediction_mode` does select simulation.
Public headers include both selection operations and low-level model helpers.

**Implication.** Callers cannot infer supported semantics from the mere presence
of a field. Export counts indicate breadth, not a defect count or a required target
size for the API.

**Replacement and migration point.** Document a small supported selection interface,
a separately versioned experimental modeling interface, and backend adapters.
Deprecate unsupported promises with a consumer inventory; do not remove helpers or
fields solely to reduce a metric.

### A11. Device discovery is coupled to analytical use

**Evidence — confirmed build dependency.** `hardware_t` accepts HIP device properties,
and `origami-headers` links `hip::host`
([CMakeLists.txt](../CMakeLists.txt#L86)). The same file sets `BUILD_SHARED_LIBS` from
an Origami-specific option before creating its library.

**Implication.** Consumers of analytical headers inherit HIP configuration. The
normal CMake variable assignment affects the Origami directory and descendants;
it does **not** propagate back into a parent's scope or automatically affect later
sibling targets. The original report overstated that part of the risk.

**Replacement and migration point.** Separate plain hardware-profile data from HIP
discovery. Choose the Origami target's library kind explicitly if that improves local
build clarity. Verify the analytical headers in a build without HIP before claiming
the dependency has been removed.

## Customization inventory

A customization point is a supported place where callers can supply behavior or
data. It is not every branch in the implementation. Core invariants—units,
identity preservation, checked sizes, and result validity—must apply to every
extension. The following inventory covers the visible selection-related axes in
the inspected files, rather than promising an inventory of every internal branch.

| Axis and current evidence | Proposed owner and extension mechanism | Required rule |
| --- | --- | --- |
| Device architecture, PCI chip distinction, CU topology: `hardware_t::get_arch_constants` in `hardware.hpp`, discovery constructors in `hardware.cpp` | Hardware facts in a versioned data profile; HIP discovery in a named adapter. Architecture instruction behavior can remain compiled code. | A new numerical profile cannot claim support for an instruction family the predictor does not understand. |
| Workload family: `model_t`, attention dispatch in `compute_ranked_latency` | Distinct GEMM and attention descriptions; explicit predictor capability checks | A predictor declares its workload domain and declines unsupported inputs. |
| TensileLite / rocRoller conversion and simulation parameters | Named adapter functions owned with their consumer; separate Formocast model object | Preserve backend execution semantics; validate required fields before scoring. |
| Analytical / simulation mode: `gemm.cpp::compute_total_latency` | A predictor object, initially built in; callable or type-erased dispatch if runtime selection is needed | Return the same cost units, status categories, model ID and revision. No planner re-entry. |
| Stream-K on/off, grid algorithm, reduction, hybrid scheduling: `streamk.cpp` | Explicit launch-policy options that generate validated plans | Workspace, resource and supported-reduction constraints remain enforced centrally. |
| Workgroup mapping, stagger, cache flags: `origami.cpp`, `gemm.cpp` | Kernel capabilities in the descriptor; choices the backend can enact in the launch plan | A tunable choice must correspond to executable backend behavior. Model hints alone cannot change a compiled kernel. |
| Heuristic coefficients, hand-tuned tables, rule specificity: `heuristics.cpp` | Versioned calibration data plus a deterministic resolver | Absent fields inherit; conflicting equal-priority assignments are errors. Record the resolved profile revision. |
| CU budget, workspace budget: `problem_t::num_cus`, config workspace fields | Per-call execution limits, normalized once | Zero-CU sentinel semantics and budget clamping are explicit; planners cannot bypass limits. |
| `ANALYTICAL_GEMM_HEURISTICS`, `_VARIANCE`, `_PICK`, `_DEBUG`: `types.cpp` | Legacy adapter parses environment into explicit session options | Parse errors are visible; environment is not reread during prediction. Forced tile choice is a selection filter, not calibration. |
| `ORIGAMI_LOG_FILE`: `logger.cpp`; rejection debug messages | Optional diagnostic observer/sink | Observer failure or disabled logging must not change the selection result. |
| Near-best threshold, arithmetic intensity and occupancy tie-breaks: `rank_configs` | Explicit ranking policy with deterministic defaults | Scores must be finite and comparable. Document grouping and tie order, including the final input-order or ID rule. |
| External caller types not owned by Origami | Named conversion first; a constrained customization-point object only if generic adaptation has multiple real users | Return the same validated library types; never bypass validation or replace core invariants. |

One subtle current behavior matters for this decomposition: ranking scans all
candidates for non-temporal cache-hint alternatives, then passes that availability
into prediction. A candidate's cost can therefore depend on the candidate set
([origami.cpp](../src/origami/origami.cpp#L676)). The first extraction must preserve
this dependency as explicit request context. Making scores candidate-independent
would be a separate model change requiring ranking-regression evaluation.

## Decision record: should Origami use tag_invoke?

**Proposed decision:** use named adapters, explicit model objects, policy options,
and versioned data as the primary extension mechanisms. Defer a general
`tag_invoke` framework. Reconsider a narrow adaptation hook when independently
owned external types need to participate in the same generic C++ operation.

`tag_invoke` is a C++ convention for customization: a callable object forwards to
an unqualified function named `tag_invoke`, passing a tag that identifies the
operation. Argument-dependent lookup finds overloads in the namespaces of the
arguments. A customization-point object (CPO) is the public callable that controls
this dispatch. CPOs can exist without `tag_invoke`.

The convention can centralize generic dispatch and let a type's owner customize
an operation without changing Origami. Its costs include indirect discovery,
overload-resolution diagnostics, interactions between fallback overloads, and
additional constraints that library authors must maintain. It is a convention,
not a C++17 standard-library facility.

| Mechanism | Good fit in Origami | Trade-off |
| --- | --- | --- |
| Named free functions | `from_tensile`, `from_rocroller`, and HIP-to-profile conversion | Easy to find and test; adding a new external type requires a named adapter. |
| Callable or template policy | Controlled C++ experiments with predictors or ranking rules | Compiler can inline calls, but template changes affect consumers and error messages need constraints. C++17 requires traits or explicit checks instead of concepts. |
| Runtime model object / type erasure | Selecting analytical versus simulation models through one facade | Indirection and ownership must be defined. `std::function` alone does not establish a stable binary plugin interface. |
| Versioned data | Calibration coefficients, domain selectors, device facts | Easier to audit and reproduce; cannot express a new model equation or architecture instruction semantics. |
| CPO, optionally using `tag_invoke` | One generic adaptation operation over external types | Useful only when open-world type participation pays for dispatch complexity. Core validation must still run afterward. |

For example, accepting `predictor(plan)` already allows swapping prediction
behavior; it does not require argument-dependent lookup. Likewise, a calibration
patch changing one coefficient is data, not a new overload.

If a CPO is eventually introduced, specify its accepted return type, ownership,
error behavior, exception policy, and overload precedence. Test absent, valid, and
ambiguous customizations and reject wrong return types at the boundary. Avoid a
universal fallback that silently accepts an incomplete external type.

Python requires explicit wrappers regardless of the C++ dispatch convention.
Separately compiled plugins require a defined binary interface, version negotiation,
allocation ownership, and callback lifetime rules; a `tag_invoke` overload does not
provide those. A C-compatible function table could be considered if independently
versioned plugins become a demonstrated requirement. That requirement has not been
established here.

This choice is reversible: named adapters can later call a narrow CPO while
continuing to produce the same normalized records. The expensive decision is the
meaning and lifetime of those records, not the spelling of customization dispatch.

## Future design: decisions and open questions

The design needs to support two activities that may deserve different interfaces:
selecting among supported kernel configurations, and authoring models for new
algorithms. A shared result and selection boundary can connect them without
requiring every model to use the same flat input record. The following recommendations
are provisional; none establishes a new implemented capability or measured speedup.

| Decision and question | Recommended starting point | Evidence or agreement needed to settle it |
| --- | --- | --- |
| **Success criterion.** Does the consumer want one winner, a shortlist to benchmark, or an explainable prediction? | Make selection quality and selection cost the primary measures for selectors. Retain absolute prediction error as a diagnostic; do not impose one output mode on every consumer. | Identify representative consumers and their selection-time budgets. Measure the chosen kernel's latency penalty, whether a shortlist retains good candidates, and tuning time avoided. |
| **Cost versus preference.** Is latency sufficient, or must workspace, energy or risk affect the choice? | Keep estimated facts separate from the policy that compares them. Preserve cycles as the near-term prediction unit; add objectives only with defined units and supported estimators. | Agree on hard constraints, tie handling and missing-estimate behavior. Decide whether “risk” means measured uncertainty or a user preference; an uncalibrated score is not a probability. |
| **Ownership.** Which model behavior belongs to Origami, and which belongs to the algorithm's library? | Let algorithm owners supply schedule-specific predictors. Keep units, result semantics, common validation and compatibility obligations in Origami; adapters translate representation, not different algorithm semantics. | Implement one independently owned predictor without editing ranking internals. Agree who maintains schedule-specific validity checks and tests against core changes. |
| **Open workload types.** Can new algorithms participate without adding fields to GEMM's configuration? | Use workload-specific records for stable supported operations. Do not treat a closed `variant` of known workloads as the final answer for independently defined algorithms. | Try a caller-owned workload type through the complete validation, planning and prediction path. Specify which assumptions remain shared and which need model-specific checks. |
| **Customization mechanism.** Do independently owned types need to participate in one generic C++ operation? | Start with explicit model objects and named adapters. Consider a narrow customization-point object, optionally using `tag_invoke`, only if generic type participation is a demonstrated requirement. | Compare the same third-party extension implemented both ways, including diagnostics and Python wrapping. A dispatch hook must not bypass validation or masquerade as a binary plugin interface. |
| **Model representation.** Must users compose equations, describe dependency graphs, or express schedules and resource contention? | Keep an optimized GEMM evaluator. Explore a separate authoring interface only to the extent the new workloads require it; do not choose expression templates before deciding when structure becomes known. | Express a small fused compute-and-communication schedule in an ordinary model object and a graph representation. Check overlap, synchronization and units; compare authoring effort, model quality and evaluation cost. |
| **Preparation and specialization.** Which inputs are fixed per build, device, graph compilation or selection call? | Offer an immutable prepared evaluator where reuse pays for preparation, alongside a runtime path for experiments. A numerical hardware profile cannot represent arbitrary new instruction or topology semantics. | Benchmark the current CPU path first. Compare preparation plus repeated calls, compiler specialization, binary size and build time. Include model/profile versions in any prepared-state invalidation rules. |
| **Safe extension.** What must a one-file addition preserve? | Require zero established-core edits for supported extension categories, plus declared applicability, deterministic profile resolution and regression evidence. | Agree on protected workload groups and acceptable latency penalties. Test overlapping profiles, before/after selections and restoration of the previous profile version. File counts alone cannot settle this decision. |

For measured candidate latencies, define selection regret as
`(t_selected - t_best) / t_best`, with `t_best > 0`. The reference best is only
the best in the measured candidate set. For example, selecting a 105 µs kernel
when the measured best is 100 µs gives 5% regret, regardless of how close either
cycle prediction was to its absolute measurement. These numbers are illustrative,
not GPU results from this analysis.

Start with three bounded experiments, not a general framework rewrite:

1. **Selection-quality baseline:** choose representative workloads and consumer
   budgets; measure current CPU evaluation cost and GPU-backed selection regret.
   Include protected workload groups and a declared broader sample. Do not use
   average improvement to hide severe individual regressions.
2. **Independent extension:** implement one workload-specific predictor owned
   outside the core. Record every required core edit and define responsibility for
   validation. Use this experiment to decide whether explicit composition suffices
   or generic C++ dispatch provides a concrete benefit.
3. **Model-authoring and preparation comparison:** describe one small fused schedule
   at two levels of detail and evaluate it over changing problems and hardware.
   Compare an ordinary model object, a graph representation and a prepared evaluator.
   Add a template-based version only where structure is known at C++ compile time.
   More detail must justify its cost through better decisions or explanations.

These experiments are proposed work, not completed tests. They can refine the
public interface without delaying the immediate input-validation and correctness
repairs. The [churn acceptance questions](churn-analysis-2026-10-02.html#edit-breadth-is-not-behavioral-reach)
make the extension criterion explicit; the C++ sketch below covers only the
near-term typed, cycle-based path.

## A concrete C++17 interface experiment

The attached [header](archive/origami-api-sketch.hpp) and
[compile-only use case](archive/origami-api-sketch.cpp) make the proposed boundary reviewable.
They declare an API in `origami_design`, separate from the shipped library. They
have no predictor implementation and do not claim source or binary compatibility.

```cpp
auto normalized = normalize(request);      // validated, owned request or error
auto plans = propose_plans(normalized, launch_options);
auto result = rank(plans, predictor, ranking_options, observer);
// scored result: candidate ID + exact launch plan + cycles + model revision
// rejected result: candidate ID + reason
```

This excerpt is explanatory pseudocode; the companion `.cpp` handles the error
variants explicitly and is the compileable example. The sketch deliberately uses
C++17 `std::variant` instead of requiring C++23 `std::expected`.

The boundary rules are part of the proposal:

1. Normalization owns a snapshot of the request. Validate dimensions, data types,
   supported layouts, overflow, unique IDs, and hardware facts before arithmetic.
   Missing required types are errors; they cannot enter byte-count arithmetic.
2. A planned request owns validated plans and the normalized context they depend on.
   Its planner enforces execution limits. A predictor can inspect a fixed plan but
   cannot mutate the request or cause the core to select another plan implicitly.
3. Prediction returns either a finite, nonnegative cost or a structured rejection.
   Ranking validates callback output, catches callback failures according to its
   documented error policy, and selects one winning plan per candidate before
   ranking candidates. Non-finite scores never enter the comparator.
4. The ranking result retains scored candidates and rejections separately. An empty
   scored list means no modeled candidate, not an executable fallback. Preserve
   partial plan rejections for explanation even if another plan for that ID succeeds.
5. All plans in one ranking call use the same predictor and profile snapshot.
   Comparing costs from different models requires demonstrated unit and calibration
   compatibility. Include model and profile revisions with retained results.
6. Predictions must depend only on the explicit request and plan plus an immutable
   model/calibration snapshot. An observer must not modify inputs or state used by
   the predictor. Type erasure cannot enforce these extension rules: revision
   labels alone do not make a stateful callback reproducible.
7. Callbacks run synchronously for this initial design. The caller must keep captured
   state alive through the call. Observer exceptions are isolated; predictor exceptions
   become numerical/model failures. A future parallel executor needs a separate
   concurrency contract. The sketch's STL types do not promise a binary interface
   (ABI) that works across different compiler toolchains.

The sketch defines one deliberately small ranking policy. `near_best_fraction`
must be finite and in [0, 1]. First choose each candidate's minimum-cost plan,
breaking equal plan costs by planner enumeration order. Stable-sort those winners
by exact cost. With minimum cost `b`, the near-best prefix consists of costs `c`
satisfying `c - b <= near_best_fraction * b`; when `b` is zero, only zero-cost
candidates enter it. Reorder that prefix by original candidate input order, keeping
the suffix in exact cost order. This anchored grouping avoids a non-transitive
approximate-equality comparator. It is a proposed policy for the experiment, not
a claim of equivalence to the current arithmetic-intensity and occupancy rules;
legacy wrappers need their own policy to preserve those rules.

The sketch illustrates GEMM and the predictor seam. A complete descriptor still
needs backend layout, epilogue and capability details. Attention, a custom planner
interface, a Python facade, and a binary plugin interface are intentionally not
implemented by the sketch. Its raw structs describe an input domain; validation,
rather than public-field syntax, establishes which combinations are meaningful.

## Calibration as reproducible input

The draft [JSON Schema](archive/origami-calibration.schema.json) and
[illustrative profile](archive/origami-calibration.example.json) demonstrate sparse patches.
They cover two coefficients as an initial format experiment, not the full current
heuristics database. The example is explicitly marked illustrative and must not be
loaded as production calibration.

```json
{"id": "tile-weight", "priority": 10,
 "match": {"architecture": "gfx942", "workload": "gemm"},
 "patch": {"weight_tile_total": 1.0}}
```

An absent `tail_loop_overhead_cycles` field inherits its prior value. Supplying
`0.0` explicitly resets it to zero. There is no “default value means absent” rule.

Resolution starts with the model's declared defaults and applies matching rules
in ascending `(priority, rule_id)` order, with rule IDs compared bytewise as UTF-8
strings. If two matching rules at the same priority assign the same
field, reject the profile even when the values happen to be equal. Disjoint patches
can combine. Rule IDs must be unique. Match the declared model ID and revision
before applying any values; an architecture name alone cannot authorize a model.
The resolved result records the profile ID/revision and the ordered rule IDs.

The schema checks document shape, known fields, explicit units in coefficient
names, and nonnegative bounds. A loader must additionally check model compatibility,
unique rule IDs, conflicts, finite values, supported architectures, and domain-specific
bounds. Neither a loader nor rule resolution is implemented here. Future production
profiles need calibration source, measurement protocol, kernel-family coverage,
hardware conditions, held-out evaluation, and model revision. Serialization alone
does not make a coefficient trustworthy.

## Additive migration and acceptance evidence

The [history-based churn analysis](churn-analysis-2026-10-02.html) measures where
changes spread and proposes concrete open-closed extension targets. Its recurring
view finds multiple production files changed in 58 of 110 commits. Calibration and
hardware profiles are promising first targets for additive extensions; the report
also identifies semantic changes that cannot honestly be reduced to one new file.

Start with fixes that expose the meaning of the current behavior. A wholesale
replacement would combine correctness changes with interface and model changes,
making ranking differences difficult to explain.

| Stage | Concrete change | Evidence required before moving on |
| --- | --- | --- |
| 1. Capture the contract | Save supported C++/Python calls, consumer ID mappings, ranking baselines, environment settings and profile values. Record current all-rejected behavior. | Reproduce the original worked example and representative TensileLite/rocRoller selections. Record supported domains and gaps. |
| 2. Repair correctness with focused tests | Fixed-plan analytical split search; input checks; batched throughput count; sparse heuristic patches. Investigate attention units/heads and rocRoller output type omission. | Invalid and overflowing inputs fail predictably; distinct splits receive distinct plans; batch scaling is correct. Approve intentional ranking changes separately. |
| 3. Add structured results and IDs | Introduce new entry points while retaining existing structs/functions. Consumer wrappers retain their existing fallback policy until explicitly migrated. | All-rejected, mixed-success, duplicate-ID, reordered-candidate and multi-plan tests. Check backend executability separately from model acceptance. |
| 4. Extract planning and profiles | Move normalized data, fixed plans, immutable options and profile resolution behind old wrappers. Separate HIP discovery. | Baseline comparison under the same settings; C++/Python conversion parity; standalone headers without HIP; installed consumer builds. Preserve candidate-set-dependent cache behavior initially. |
| 5. Expose proven extension seams | Built-in predictor objects and named adapters first; external policies only with documented use cases. | Model capability, callback lifetime/error, profile conflict and deterministic tie tests. Measure overhead on realistic candidate counts before promising performance. |
| 6. Retire obsolete interfaces deliberately | Deprecate only after an inventory of actual callers and an agreed source/binary compatibility window. | Supported TensileLite, rocRoller and Python integrations pass with migration examples. Version any changed exported layouts or symbols. |

Binary compatibility deserves a separate decision. Adding fields to exported C++
structs changes their layout. Prefer new types and new entry points for the first
migration, with explicit adapters from existing types. Keeping names alone does not
preserve binary compatibility. The compile-only experiment cannot prove installed
consumer compatibility.

The first useful implementation slice is a fixed-plan prediction boundary plus
structured rejection results and focused tests. That slice directly addresses the
planning recursion and sentinel-result problems, and provides a place to test
future predictor customization. GPU measurements remain necessary to evaluate
ranking quality after formula or calibration changes.
