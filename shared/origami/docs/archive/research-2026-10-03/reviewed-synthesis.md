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
