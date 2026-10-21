---
title: "Input binding: compile-time specialization versus runtime reuse"
date: "2026-10-03"
lang: en
---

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

## 2. Current code: dependencies cross record boundaries {#binding-current}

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

## 4. A specialization must not silently accept different inputs {#binding-safety}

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

## 5. Give runtime preparation the same opportunity {#binding-preparation}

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
