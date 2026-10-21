# Reviewed idea cards

These reading versions incorporate the saved citation corrections and the subsequent
local review. Mechanisms and experiments are proposals for Origami. Evidence
paragraphs describe the cited work within the scope recorded by the source checks;
they do not claim a new literature-verification run. Detailed original arguments,
measurements, secondary leads, and verifier notes remain in the linked audit.

### F1-costmodels-1: Cost kinds, explicit rejection reasons, and binding-term reports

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

### F1-costmodels-2: Consumer-selected evaluation effort and reusable measured results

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

### F1-costmodels-3: Inject measured intermediates to attribute model error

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

### F1-costmodels-4: Fit analytical coefficients against selection quality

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

### F1-costmodels-5: Use Origami to prune measured search or provide a prior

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

### F1-costmodels-6: Analytical predictions as features for a learned selector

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

### F1-costmodels-7: Reduced candidate sets and cautious learned steering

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

### F2-staging-1: One model with explicit static and dynamic inputs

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

### F2-staging-2: An explicit task graph with optional staged evaluation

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

### F2-staging-3: Equality saturation for offline model transformations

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

### F2-staging-4: Sampled winner regions before exact symbolic regions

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

### F2-staging-5: Certified shortlists using interval or affine evaluation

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

### F2-staging-6: Distill the selected candidate into a tree or region table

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

### F2-staging-7: Record binding branches before differentiating the model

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

### F3-criticalpath-1: A hierarchy of named resource bounds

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

### F3-criticalpath-2: Contention-aware memory costs with a fixed-point solve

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

### F3-criticalpath-3: Timed event graphs and scheduling bounds for the K loop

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

### F3-criticalpath-4: Statistical critical paths with shared uncertainty sources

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

### F3-criticalpath-5: Hardware what-ifs with fixed and reselected configurations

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

### F3-criticalpath-6: Comparable costs and data movement for fused regions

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

### F3-criticalpath-7: Escalate model detail when the decision is uncertain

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

### F4-uq-1: Describe sensitivity over feasible candidate sets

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

### F4-uq-2: Win probabilities with explicit covariance assumptions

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

### F4-uq-3: Calibrate shortlist risk rather than assuming a near-best band is confidence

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

### F4-uq-4: Allocate measurements using a calibrated model prior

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

### F4-uq-5: Compare model fidelities before building a ladder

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

### F4-uq-6: Tail-risk change gates and diverse shortlists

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

### F4-uq-7: Sample boundaries and regimes for regression coverage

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

### F5-cpp-1: Choose extension axes before choosing dispatch machinery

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

### F5-cpp-2: One model evaluated by several algebras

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

### F5-cpp-3: A cost-query interface with explicit validity and target behavior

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

### F5-cpp-4: Generate specialized C++ from owner-authored models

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

### F5-cpp-5: A versioned cost-expression tape with interchangeable evaluators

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

### F5-cpp-6: An explicit binary boundary for independently released models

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

### F5-cpp-7: Declare fields once while keeping their semantics explicit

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

### F6-crossfield-1: Circuit-timing uncertainty as a model-analysis analogy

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

### F6-crossfield-2: Correct model residuals without replacing the analytical model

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

### F6-crossfield-3: Complete a sparse shape-by-candidate performance matrix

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

### F6-crossfield-4: Dimensionless regime coordinates and consistency checks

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

### F6-crossfield-5: Plan diagrams for reduction and model-change analysis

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

### F6-crossfield-6: Portfolio-style measurement and regression risk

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

### F6-crossfield-7: Metamorphic tests with explicit domains and expected sensitivities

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
