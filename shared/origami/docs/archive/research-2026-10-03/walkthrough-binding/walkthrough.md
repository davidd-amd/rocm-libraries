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

## 1. Choose when each input becomes fixed {#binding-boundary}

**Binding** means supplying an input and promising it remains unchanged for a
particular evaluator or request. C++ compile-time binding lets a compiler see a
constant. Runtime binding stores a value for reuse without generating new machine
code. Both can remove repeated work, but their costs and validity rules differ.

<figure>
@@DIAGRAM@@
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

## 2. Current code: dependencies cross record boundaries {#binding-current}

The following excerpts are pinned to source version
`413bdefb94ab43c65c944a345c7fdae123f53827`. General matrix multiplication (GEMM)
uses a context that already computes reusable values once within an evaluation.
Even the number of usable compute units combines hardware information with a
per-problem cap; heuristics consult all three records:

@@CURRENT_CONTEXT@@

Likewise, matrix-instruction count comes from the configuration, but instruction
latency also needs the problem's instruction datatype:

@@CURRENT_COMPUTE@@

Therefore “hardware and configuration are fixed” does **not** establish that this
entire compute term is fixed. The datatype must be fixed too. Conversely, placing
that datatype in `problem_t` does not force it to remain dynamic if the graph
compiler already knows it.

Iteration count, tail work and utilization have another dependency pattern:

@@CURRENT_ITERATIONS@@

The steady-state phase combines the terms as follows:

@@CURRENT_PHASE@@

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

## 3. Eight combinations are a test matrix, not eight public APIs {#binding-matrix}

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

@@BINDING_POLICIES@@

The evaluator reads each input through its binding, then calls the same scalar
phase formula. The bitmask is a test convenience for enumerating combinations,
not a proposed end-user interface:

@@BINDING_EVALUATOR@@

The formula itself is ordinary `constexpr` C++; it does not build expression
templates. Preserving its operation order keeps this comparison about binding
inputs rather than also changing floating-point arithmetic:

@@PHASE_FORMULA@@

## 4. A specialization must not silently accept different inputs {#binding-safety}

A compiled profile is a promise, not a hint. If a profile says instruction latency
is 10 but a caller supplies 20, ignoring the supplied value produces the wrong
answer. This example checks compatibility and falls back to the runtime evaluator:

@@CHECKED_EVALUATION@@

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

## 5. Give runtime preparation the same opportunity {#binding-preparation}

Suppose hardware latency and instruction count repeat, but problem terms change.
A runtime object can multiply those stable values once and retain the result.
It can also retain overlap and conversion information without encoding them in
C++ types:

@@PREPARED_RUNTIME@@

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

## 6. Measure the residual work, then account for what was excluded {#binding-measurement}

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

@@BENCHMARK_RESULTS@@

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

## 7. Where deferred instantiation and expression templates belong {#binding-types}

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

## 8. What this unlocks, and the next adoption test {#binding-migration}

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

## 9. Reproduce and inspect {#binding-reproduce}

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
