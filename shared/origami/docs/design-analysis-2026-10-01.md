# Origami library design analysis

Date: 2026-10-01  
Design questions updated: 2026-10-03  
Clang-UML rerun verified: 2026-10-03  
Source version: `73b04523f32a0c8eca4ca92d367a0b34af2ad1e9`  
Scope: `shared/origami`, its C++ and Python interfaces, and its direct hipBLASLt and
TensileLite integration points

## Executive summary

Follow-up: [design boundaries, anti-pattern atlas, and customization decision](design-followup-2026-10-02.html).

Companion: [45 before-and-after examples and the library mental model](design-examples-2026-10-02.html).

Origami predicts the performance of candidate graphics processor kernels and ranks
those candidates without benchmarking each one at runtime. Its primary production use
is General Matrix-Matrix Multiplication (GEMM) solution selection in hipBLASLt. The
component also contains Stream-K scheduling policy, an analytical Flash Attention
model, hardware calibration tables, and a TensileLite-specific simulator called
Formocast.

The implementation has a strong functional center: callers provide a problem, a
hardware description, and candidate configurations, and receive a deterministic
ranking. The code also has broad unit and ranking-regression coverage. However, the
public data structures now carry several unrelated responsibilities. They serve as
user-facing input, internal intermediate state, backend interchange formats, Python
binding schemas, and binary-interface types. That coupling makes model changes spread
through the library and its consumers.

Static and compiler-aware analysis found that complexity is concentrated in a small
number of functions. The largest functions combine scheduling, cache behavior,
empirical corrections, and ranking policy. The Clang static analyzer also found four
input-dependent division-by-zero paths. These paths are reachable only when dimensions
or hardware values violate the model's intended domain, but the public entry points do
not enforce that domain.

The recommended direction is to preserve the existing selection behavior while
introducing explicit boundaries: typed workload descriptions, validated normalized
inputs, a separate launch plan, independent prediction engines, and a ranking result
that records validity and rejection reasons. This structure would let the team change
the analytical formulas without repeatedly changing the public interface.

## Future design: decisions and questions

Design for choosing good kernels and reducing tuning. Evaluate that outcome
separately from exact runtime prediction: a model can estimate cycle counts
imperfectly and still choose the best candidate.

Externally, think of a scoring function plus selection, like the planning part of
a compiler or database optimizer. Internally, think of a parameterized critical-path
cost model for GPU schedules. This is a conceptual model, not a claim that the
implementation contains a general graph engine. Origami predicts costs; it does
not compute matrix results like Blaze or Eigen.

The recommended direction is to separate prediction facts from ranking policy,
keep typed workload descriptions, and let algorithm owners supply schedule-specific
models. Keep the optimized GEMM path while testing whether an independent
model-authoring interface is needed. Resolve these questions before extending the API:

- Does each consumer need a winner, a tuning shortlist, or an explainable cost estimate?
- Do custom models need ordinary callables, runtime graphs, or C++ customization-point dispatch?
- Which inputs can be prepared once, and which must remain variable?
- Which workloads must an extension preserve, even when it adds only one file?

The [design decision agenda](design-followup-2026-10-02.html#future-design-decisions-and-open-questions)
pairs each question with a provisional recommendation and an experiment or
acceptance criterion. These are proposals, not implemented capabilities. The
source and churn baselines are unchanged; the earlier committee review does not
cover this addition.

## Current responsibilities

The current library contains six distinct capabilities:

1. Hardware discovery and calibration. `hardware_t` converts HIP device properties
   into compute-unit, cache, clock, memory-bandwidth, and matrix-instruction data.
2. Kernel representation. `config_t` combines tile geometry, occupancy, cache hints,
   Stream-K settings, workspace limits, prediction mode, backend identity, and
   TensileLite-specific parameters.
3. Launch policy. The Stream-K code selects grid size, reduction strategy, and the
   static or dynamic scheduling mode. Additional functions select workgroup mapping
   and stagger behavior.
4. Analytical prediction. The GEMM model predicts memory, compute, conversion,
   main-loop, epilogue, and reduction costs. The attention model predicts a pipelined
   sequence of load, matrix-instruction, softmax, and store stages.
5. Simulation. Formocast models TensileLite kernels with a more detailed execution
   simulation.
6. Integration. C++ consumers use Origami from TensileLite and rocRoller, while the
   Python package exposes both low-level model functions and higher-level PyTorch
   selectors.

The main selection path is:

```text
problem_t + hardware_t + vector<config_t>
                    |
                    v
       feasibility and rejection rules
                    |
                    v
       launch and cache context derivation
                    |
          +---------+---------+
          |                   |
          v                   v
    GEMM/attention       Formocast simulation
      estimation
          |                   |
          +---------+---------+
                    v
            predicted latency
                    |
                    v
       stable sort and tie-breaking
                    |
                    v
          prediction_result_t
```

The public selection functions are declared in
[`origami.hpp`](../include/origami/origami.hpp). GEMM context construction begins in
[`gemm.cpp`](../src/origami/gemm.cpp#L51), while ranking and tie-breaking begin in
[`origami.cpp`](../src/origami/origami.cpp#L660).

## What is working well

The core API is easy to explain. `rank_configs`, `select_config`, and
`select_topk_configs` express the central operation directly. Ranking is deterministic,
and stable sorting preserves input order where later policy does not distinguish two
candidates.

The GEMM implementation computes shared derived values in `context_t`, including grid
dimensions, the effective compute-unit budget, launch parameters, operand traffic,
occupancy, and workgroup mapping. This is preferable to independently recomputing those
values in every latency component.

The test suite covers many model primitives and architecture combinations. It contains
147 C++ test cases and 103 Python test functions. Seven architecture-specific ranking
files cover approximately 200 problem shapes. The installed-header verification target
also compiles each public header independently.

The project has started separating backend-specific data through `backend_params_t`.
That is the right dependency direction even though the current representation still
needs refinement.

## Verified compiler-derived type view

The corrected Clang-UML collector produced a class diagram from all 22
replay-validated translation units on October 3. The 43,492-byte PlantUML document
contains 84 named type declarations, 52 under `origami::`. These include
standard-library types and template instantiations, not just public API types.

![Compiler-derived config_t relationships](archive/clang-uml/2026-10-03/config-relations.svg)

This focused rendering preserves all nine outgoing `config_t` relationships in
the captured PlantUML, covering eight types. Hollow diamonds denote aggregation as
emitted by Clang-UML; the dashed arrow denotes a type dependency. Member labels
are preserved. Scalar fields and methods are omitted; this is not a call graph
or a claim about ownership lifetimes.

The view corroborates the source finding that `config_t` combines geometry,
scheduling choices, prediction mode and backend representation. The full diagram
also records `gemm::context_t` dependencies on problem, hardware and configuration
types, together with heuristic and derived scheduling state. These relationships
support separating inputs, policy and derived state. They do not select a
customization mechanism, prove runtime call paths, or establish a performance gain.

The original failure was in SWC's toolchain integration: Clang-UML could not locate
the compiler-provided `stddef.h`, and the collector discarded the error output.
The permanent collector correction resolves the matching RTTI compiler's resource
directory, passes it explicitly, and retains quiet-mode diagnostics in `stderr.raw`.
The compile database is not rewritten; no image rebuild was needed.

The corrected run exited with code 0, empty diagnostics, no truncation and matching
diagram/output hashes. Regression validation passed 172 unit/contract tests and a
separate real-image smoke test that includes standard-library headers. The other
tools' three opt-in image smoke tests were not run. These are tooling checks, not
Origami runtime tests or GPU measurements. The earlier committee review does not
cover this correction or the new figure.

Retained artifacts: [full PlantUML](archive/clang-uml/2026-10-03/origami-classes.puml),
[collection receipt](archive/clang-uml/2026-10-03/receipt.json),
[reproduction notes](archive/clang-uml/2026-10-03/README.md), and
[local integrity verifier](archive/clang-uml/2026-10-03/verify.py).

## Correctness and contract findings

### Analytical grid selection does not evaluate candidate splits

The `grid_analytical` loop calls `compute_total_latency` with the same unchanged
configuration for every proposed split. It then assigns `best_latency` and
`best_split` unconditionally after the comparison. See
[`streamk.cpp`](../src/origami/streamk.cpp#L286).

The resulting grid is the last permitted split rather than the split with the lowest
predicted latency. When `config.grid_selection` is itself `analytical`, total-latency
calculation can also re-enter analytical grid selection through `context_t`.

Implication: this policy cannot currently be treated as an analytical optimizer. It
needs a prediction operation that accepts an explicit proposed launch plan and does
not rediscover that plan recursively.

### Public inputs are not validated before arithmetic

`config_t` provides `is_valid()` and `validate()`, but `rank_configs` does not call
them. GEMM and attention total-latency functions rely on `assert(config.is_valid())`,
which is absent in release builds. `problem_t` and `hardware_t` do not provide an
equivalent complete validation operation.

The Clang static analyzer reported possible division by zero at:

- [`streamk.cpp:58`](../src/origami/streamk.cpp#L58), when the number of K iterations
  per tile is zero.
- [`streamk.cpp:389`](../src/origami/streamk.cpp#L389), when the effective compute-unit
  count is zero.
- [`streamk.cpp:423`](../src/origami/streamk.cpp#L423), when the output tile count is
  zero.
- [`streamk.cpp:443`](../src/origami/streamk.cpp#L443), when the selected grid is zero.

The analyzer also reported a possible zero divisor in workgroup mapping at
[`origami.cpp:345`](../src/origami/origami.cpp#L345). Valid normal inputs appear to
keep the slab width positive, so this warning is lower confidence. The invariant is
nevertheless implicit.

Implication: invalid dimensions or incomplete hardware descriptions can produce
undefined behavior instead of a predictable error. A single validation and
normalization boundary would remove these paths and document the accepted domain.

### Batched performance reporting omits the batch count

`compute_perf_gflops` reads `problem.batch` but calculates the operation count as
`2*M*N*K`. See [`origami.cpp`](../src/origami/origami.cpp#L881). The Clang analyzer
reported `batch` as a dead store.

Implication: reported throughput for a batched GEMM is lower than the corresponding
aggregate throughput by a factor equal to the batch count.

### Rejection is encoded as maximum latency

The ranking implementation uses `numeric_limits<double>::max()` for rejected
candidates. If every candidate is rejected, it returns the rejected candidates as a
fallback. See [`origami.cpp`](../src/origami/origami.cpp#L660).

`prediction_result_t` contains only a latency and copied configuration, so callers
cannot distinguish a valid prediction from a fallback candidate. Debug logs may carry
a rejection reason, but the result does not.

Implication: failure information is lost at the library boundary. This makes fallback
behavior difficult to inspect and prevents callers from making informed decisions.

### Equality does not represent model equivalence

`config_t::operator==` and its hash include many fields but omit occupancy,
`grid_selection`, workspace size, workspace bytes per output element, and the caller's
index. See [`types.hpp`](../include/origami/types.hpp#L610). Several omitted fields
change launch selection or predicted latency.

Clang-tidy also reports that the `noexcept` equality and hash wrappers can invoke
operations that are not declared non-throwing.

Implication: two configurations can compare equal while producing different model
results. The type needs either full value semantics or a separately named key that
states exactly which fields define identity.

### Heuristic merging cannot express sparse overrides

The documentation for `heuristic_params_t::merge_with` says that only non-default
values replace prior values. Its implementation copies every field. See
[`heuristics.cpp`](../src/origami/heuristics.cpp#L154). Because a parameter value does
not record whether it was explicitly supplied, the documented operation cannot be
implemented reliably with the current type.

Implication: a more-specific heuristic can reset unrelated values established by a
less-specific rule. Each override should use optional fields, a presence mask, or a
separate patch type.

## Attention-model findings

The attention interface is materially less mature than the GEMM interface.

The Python selector accepts `kv_heads`, documents support for grouped-query and
multi-query attention, and stores the value. It does not place that value into
`problem_t`, because the C++ type has no corresponding field. See
[`selector.py`](../python/src/origami/selector.py#L474) and its problem conversion at
[`selector.py`](../python/src/origami/selector.py#L692).

The attention cache model passes `hardware.L2_capacity * 1024` to a function whose
parameter is documented in bytes. `hardware_t` already obtains L2 capacity from the
HIP byte-valued property. See [`attention.cpp`](../src/origami/attention.cpp#L365).

The total-latency formula also contains fixed assumptions: two workgroups per compute
unit and an adjustment factor of eight. See
[`attention.cpp`](../src/origami/attention.cpp#L655). These may be useful calibrated
defaults, but the code does not identify their supported kernel family or calibration
source.

Implication: the API currently promises a wider attention domain than the data model
can represent. Attention should have its own typed problem and candidate structures,
including query heads, key/value heads, causal mode, pipeline depth, and any other
variables used to define the supported kernel family.

## Public-interface findings

The C++ headers contain 76 export annotations. The Python package explicitly exports
67 names. Both interfaces expose low-level cache calculations, internal contexts,
mapping helpers, and simulator details in addition to selection operations.

The Python binding has drifted behind the C++ types. At this source version it does
not expose `config_t::stream_k`, `target`, `index`, or `cache_hints_d`; the two newest
Tensile parameters; or `workgroup_mapping_t::wgmxccsplitk`. `staggerU_t` is imported
but omitted from `__all__`. See
[`bindings.cpp`](../python/src/origami/bindings.cpp#L133) and
[`__init__.py`](../python/src/origami/__init__.py#L101).

Several public fields currently have no model behavior:

- `config_t::cluster_dim` is logged and included in equality, but not used to predict
  latency.
- `config_t::grvw_a` and `grvw_b` are not read by implementation sources.
- `problem_t::c_dtype` is not read by implementation sources.
- `config_t::target` is not read by implementation sources.

Implication: callers cannot determine from the type whether a value is required,
optional, backend-specific, metadata-only, or currently unsupported. Adding fields
also changes an exported C++ structure and requires a separate manual Python update.

## Consumer integration findings

TensileLite builds one Origami configuration for each serialized solution and uses the
configuration's local index to recover the matching solution after ranking. The two
vectors must remain positionally aligned. See
[`PredictionLibrary.hpp`](../../../projects/hipblaslt/tensilelite/include/Tensile/PredictionLibrary.hpp#L55)
and its serialization logic in
[`Serialization/PredictionLibrary.hpp`](../../../projects/hipblaslt/tensilelite/include/Tensile/Serialization/PredictionLibrary.hpp#L75).

Implication: candidate identity is implicit and fragile. Origami should accept an
opaque candidate identifier and return it unchanged, rather than storing the index as
an ordinary configuration field.

The rocRoller adapter populates A, B, and matrix-instruction types but leaves C and D
at `None`. See
[`solution_selection.cpp`](../../../projects/hipblaslt/library/src/amd_detail/rocblaslt/src/rocroller/solution_selection.cpp#L224).
The GEMM model uses `d_dtype` to calculate output traffic and epilogue cost.

The new example probe observed `data_type_to_bytes(None) == -0.125`: invalid types
map to `-1` bits, then division by eight produces a negative byte count. This
corrects the earlier inference that the omission merely skips output cost.

Implication: rocRoller selection risks invalid output-cost arithmetic and
conversions. The adapter should either
provide complete output types or call an explicitly documented model that excludes
the epilogue.

The hipBLASLt testing guide records a related integration gap: an Origami change runs
hipBLASLt checks, but Origami's own suite does not exercise the hipBLASLt call site.
See [`TESTING.md`](../../../projects/hipblaslt/TESTING.md#L1015).

## Change frequency and architectural coupling

The [churn analysis](churn-analysis-2026-10-02.html) examines 116 non-merge commits
under `shared/origami`. After six declared structural/mechanical exclusions,
76 of 110 commits changed multiple Origami paths, and 58 changed multiple
production-code paths even without tests, baselines and build files. The median
change touched three Origami paths; the 90th percentile touched nine.

`gemm.cpp` changed in 36 recurring commits, `hardware.hpp` in 29, and `types.hpp`
in 22. Hardware header/implementation changed together 19 times; types/GEMM
changed together 15 times. These are associations, not proof that the edits were
all necessary. The report includes actual commit case studies, recent windows,
standalone figures, CSV evidence, and the exact exclusions.

The proposed open-closed target is zero edits to established core code when adding
another supported profile, policy or adapter. A single new data profile is feasible
after shared discovery, validation and packaging exist. New workload semantics and
global invariants still require deliberate core changes; tests and composition
work must not be hidden to satisfy a one-file count.

## Complexity findings

The `lizard` scan examined 15,499 non-comment source lines across 586 C++ and Python
functions. The average cyclomatic complexity was 3.8, while 27 functions exceeded the
tool's default threshold of 15.

| Function | Cyclomatic complexity | Non-comment lines |
| --- | ---: | ---: |
| `select_workgroup_mapping` | 84 | 215 |
| `estimate_cache_hit_rates` | 70 | 208 |
| `calculateStoreL1Request` | 69 | 85 |
| `compute_tile_latency` | 63 | 272 |
| `compute_epilogue_latency` | 53 | 290 |
| `predict_workgroup_mapping` | 41 | 101 |
| `select_staggerU` | 41 | 124 |
| `compute_total_latency` | 35 | 71 |
| `Formocast::predictedPerformance` | 35 | 207 |

Clang-tidy measured the same concentration with a different cognitive-complexity
metric. It reported values of 301 for GEMM tile latency, 228 for epilogue latency, 166
for cache-hit estimation, and 165 for workgroup-mapping selection.

Implication: model equations and policy branches cannot be reviewed or tested in
small independent units. Decomposition should follow domain outputs rather than
arbitrary line-count limits: operand traffic, cache residency, compute pipeline,
epilogue plan, reduction cost, and final latency composition.

## Duplication findings

The C++ clone scan found 151 clone groups covering 1,322 of 19,586 scanned lines,
or 6.75%. Some matches are license and documentation boilerplate. The relevant
implementation duplication includes:

- Work-utilization and output-utilization calculations shared by GEMM and attention.
- Memory-bandwidth saturation calculations shared by GEMM and attention.
- Global cache-fit calculations shared by GEMM and attention.
- Two closely related Stream-K runtime formulas.
- Parallel cache and store calculations inside Formocast.

The Python row reported 32 clone groups and 10.40% duplicated lines, primarily in the
two high-level selectors and their tests. The aggregate clone percentage is not
meaningful because the fixed Python scan also included the generated YAML ranking
baselines, which contain deliberate repeated data.

Implication: shared mathematical primitives would reduce divergence between models,
but common code should be extracted only where the units and semantics are identical.
The attention L2-unit discrepancy illustrates the risk of copying similar formulas
without a shared typed representation.

## Header and build findings

The source include graph contains six inferred components and nine directed edges,
with no cycles. The highest-impact headers are:

| Header | Files transitively affected |
| --- | ---: |
| `origami/types.hpp` | 14 |
| `origami/hardware.hpp` | 13 |
| generated `origami_export.h` | 10 |
| `origami/math.hpp` | 9 |
| `origami/heuristics.hpp` | 6 |

The authoritative CMake graph contains a shared `origami` target, an interface
`origami-headers` target, the header-verification object target, and HIP dependencies.
The interface header target links `hip::host`, so every consumer of Origami's public
headers inherits the HIP dependency. See
[`CMakeLists.txt`](../CMakeLists.txt#L86).

The isolated SWC build succeeded and produced `liborigami.so.1.0`. It created 22
compile commands: 10 implementation translation units and 12 generated translation
units that independently compile the public headers. Every command passed compiler
replay.

The include cleaner suggested 54 direct includes and 12 removals across the 22
translation units. Most additions are in implementation files that currently obtain
standard-library and HIP declarations through other headers. These suggestions need
normal compilation after application, but the volume establishes that the current
include boundaries are implicit.

Implication: splitting `hardware_t` device discovery from the hardware profile would
remove HIP from the analytical core. Adding direct includes before larger header
changes would make dependencies explicit and reduce accidental build breakage.

The top-level CMake file also assigns the directory-scoped `BUILD_SHARED_LIBS` variable from an
Origami-specific option. See [`CMakeLists.txt`](../CMakeLists.txt#L58). As a
subdirectory, this affects its own directory scope and descendants. It does not
propagate to the parent or later sibling directories through this normal variable
assignment. An explicit target kind would make the local choice clearer.

## Other static-analysis results

`cppcheck` emitted 174 records: 128 informational missing-include records, 45 style
records, and one performance record. It emitted no error- or warning-severity defect
records. Its useful results overlap with the compiler-aware analysis:

- The ineffective `best_latency` and `best_split` assignments in analytical grid
  selection.
- The unused `batch` value in throughput calculation.
- Dead assignments and duplicate branches in Formocast.
- Unsigned values compared with zero using `< 0`-equivalent conditions.

Clang-tidy emitted 1,512 unique project diagnostics after repeated header diagnostics
were deduplicated. Most are mechanical or policy-dependent: 564 const-correctness
suggestions and 255 warnings about public members account for more than half. The
important groups are 181 narrowing conversions, 23 multiplication-width warnings, 22
cognitive-complexity warnings, two possible exception escapes from `noexcept`
functions, and the unchecked environment parsing in
[`types.cpp`](../src/origami/types.cpp#L28).

These counts are diagnostic inventory, not defect counts. In particular, public
members are an intentional property of the current aggregate-style API. A blanket
clang-tidy rewrite would create a large compatibility-sensitive diff without resolving
the architectural problems.

## Test-design implications

The ranking regression suite compares current results with saved results generated by
the same model. This catches unintended ranking changes, but it does not establish that
the rankings match measured hardware performance. See
[`test_ranking_regression.py`](../python/tests/test_ranking_regression.py#L112).

The saved tuple contains macrotile dimensions, matrix-instruction dimensions,
occupancy, and workgroup mapping. It does not contain many of the newer modeled
parameters. A change can therefore select a different backend configuration while
producing the same saved tuple.

The library needs three distinct forms of evidence:

- Unit tests for formulas, constraints, and error behavior.
- Saved-result tests that make intentional ranking changes reviewable.
- Hardware measurements that assess top-1 accuracy, top-k recall, and performance
  regret relative to the measured best candidate.

Passing the first two does not demonstrate predictive accuracy. Hardware measurements
should record device identity, clock assumptions, model-profile version, candidate
set, and measurement method.

## Recommended architecture

### Domain types

Use separate `GemmProblem` and `AttentionProblem` types. Each should contain only
parameters that define that workload. Represent backend-neutral kernel geometry
separately from backend-specific parameters.

Use strong types or named records for quantities that are currently interchangeable
integers: bytes, bits, cycles, frequencies, compute units, XCDs, tile counts, and
split factors. This would address many of the narrowing and easily-swapped-parameter
diagnostics while making units visible in function signatures.

### Normalization and validation

Introduce one operation that transforms external input into a validated model input.
It should reject zero dimensions, unsupported data types, incompatible matrix
instructions, zero compute units or XCDs, invalid enum values, and backend parameter
mismatches. It should also resolve defaults and the effective compute-unit budget.

Internal model functions can then accept only normalized inputs and rely on their
invariants without repeated defensive checks.

### Launch planning

Represent grid size, split factor, reduction strategy, tile schedule, workgroup
mapping, and stagger settings in a `LaunchPlan`. Scheduling functions should produce
candidate launch plans without invoking total-latency selection recursively.

The prediction engine can score a concrete `(problem, kernel, hardware, launch plan)`
tuple. A separate policy can compare alternative plans.

### Prediction results

Replace maximum-double rejection with an explicit result:

```cpp
struct prediction_t {
    candidate_id id;
    prediction_status status;
    rejection_reason rejection;
    double cycles;
    latency_breakdown breakdown;
    launch_plan launch;
};
```

An opaque candidate identifier removes TensileLite's positional coupling. A latency
breakdown makes model changes observable without requiring debug-log parsing.

### Model and backend boundaries

A useful physical split is:

```text
origami-core
  domain types, validation, launch plans, ranking, common math

origami-gemm
  GEMM feasibility and analytical latency model

origami-attention
  attention-specific problem and analytical latency model

origami-tensilelite
  Tensile parameter translation and Formocast

origami-hip
  HIP device discovery and hardware-profile construction

origami-python
  generated or parity-tested bindings and high-level selectors
```

This does not require six separately shipped libraries. The names describe dependency
boundaries that can first be implemented as private targets or directories.

### Calibration profiles

Move architecture constants, instruction latency tables, CMS efficiencies, rejection
rules, and learned thresholds into a versioned calibration representation. Each value
should record units, applicable architecture and chip variant, supported workload
domain, and measurement provenance. Generated C++ tables can preserve startup and
deployment behavior if runtime data loading is undesirable.

## Prioritized work

### Priority 0: correctness

1. Repair or remove `grid_selection_t::analytical` and add tests that demonstrate a
   non-final split can win.
2. Add release-build validation before any model arithmetic.
3. Include batch in GEMM throughput reporting.
4. Verify and correct the attention L2-capacity unit conversion.
5. Either model `kv_heads` or remove the unsupported claim from the attention selector.
6. Populate output types in the rocRoller adapter.

### Priority 1: observable behavior

1. Add prediction status, rejection reason, and latency breakdown.
2. Expand saved ranking identities to every model-affecting candidate field.
3. Add C++/Python field-parity tests.
4. Add direct tests for invalid inputs and every analyzer-reported arithmetic boundary.
5. Add an Origami-to-hipBLASLt integration test for candidate identity and field
   translation.

### Priority 2: structural decomposition

1. Extract launch planning from `context_t` and total-latency calculation.
2. Split the GEMM cache, main-loop, and epilogue calculations into independently
   testable units.
3. Extract shared GEMM/attention mathematical primitives where their units and
   semantics match.
4. Separate HIP device discovery from the pure hardware profile.
5. Move Formocast behind a TensileLite adapter boundary.

### Priority 3: compatibility and packaging

1. Define the supported public C++ and Python interfaces.
2. Move diagnostic and model-internal functions out of the default public surface.
3. Select the Origami target's library kind explicitly instead of assigning
   `BUILD_SHARED_LIBS` in its directory.
4. Use one version source for the C++ package and Python distribution.
5. Complete the existing wheel restructuring work before introducing another package
   layout.

## Analysis method and limitations

The source-only analysis used the immutable `sw-craftsmanship:local` image with digest
`sha256:cd7766ad7528859be7c318b109b6d7c2a33436ef7b43b6db123bbf3e7a68af83`.
Because the fixed source-analysis profiles expect sibling `cpp/` and `python/`
directories, the run used a temporary read-only snapshot that placed Origami's C++
headers, sources, and tests under `cpp/` and its Python tree under `python/`.

The compiler-aware analysis used `sw-craftsmanship-rocm:local` with digest
`sha256:3d7fe5952cf5f7f141306559a783d4210f11c341ee93dc11e3c4624b7f33cb2b`.
The compile database hash was
`sha256:170e2aec52d5198d4f5975c427d9dda11cd4e5969f65748b6f5c38179155fbb4`.

The original Clang UML attempt did not produce its required diagram and remains
failed evidence. The October 3 corrected-collector rerun supplies the retained type
diagram above. It used the same immutable image and a new isolated build from
`413bdefb94ab43c65c944a345c7fdae123f53827`; the tracked Origami tree is identical
to the original source version (`7a3dbb0a7a437499485803c8fe4383829a1a25ce`).
Its compile database hash is
`sha256:5d2119a3cd5cdc50b9c7843a1b690121309a1707e1773114a00d3f47c587b8d1`.
This is a fresh CMake-generated database for the snapshot, not a rewrite of the
original database. An intervening live-source replay was rejected because an
unrelated report file changed; the snapshot avoids concurrent documentation edits.
Both builds compiled the library and verified public headers; neither enabled or
ran Origami's C++ or Python test suites.

Raw analysis artifacts were retained under `/tmp/swc-origami-20261001/`. These paths
are temporary and are not part of the repository.
The successful Clang-UML rerun's diagram, logs, receipts, configuration and compile
database are retained under `docs/archive/clang-uml/2026-10-03/`.
