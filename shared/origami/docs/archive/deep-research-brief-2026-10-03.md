# Origami project brief for divergent research

Prepared 2026-10-03 from the October 2, 2026 developer-meeting transcript
(participants: David Dixon, Ryan Swann, Andrew Whittle) and the Origami source in
rocm-libraries at commit `413bdefb94a` (`shared/origami`). Timestamps such as
(0:19) locate turns in the cleaned transcript. Sections A, B and C keep three kinds
of statement apart: what the code does today, what developers said they want or
believe, and what earlier design notes proposed. None of B or C has been
implemented or measured.

## A. Current implementation (verified in source)

Origami is a C++17 library with nanobind Python bindings. Callers pass a workload
description, a hardware description and a list of candidate kernel configurations;
Origami predicts a cost for each candidate and returns them ranked. It does not
generate kernels, run them, or compute matrix results.

- **Public operations** (`include/origami/origami.hpp`): `select_config` (one
  winner), `rank_configs` (sorted list), `select_topk_configs`,
  `select_config_mnk`, plus sub-selectors `select_workgroup_mapping` and
  `select_staggerU`, and `compute_perf_gflops`.
- **Three input records.** `problem_t` holds M, N, K, batch, an optional CU budget,
  transposes, data types, MX block sizes, and one attention field (`q_heads`)
  added to the GEMM record. `config_t` holds macro-tile and matrix-instruction
  shapes, occupancy, workgroup mapping, cache hints, workspace, Stream-K mode,
  reduction strategy, grid-selection algorithm, a `prediction_mode`
  (`estimation` or `simulation`), a `target_t` backend tag (`tensilelite`,
  `rocroller`, `triton`; `generic` and `composable_kernel` declared but
  unsupported), and TensileLite-specific parameters. `hardware_t` is a runtime
  object built from HIP device properties or a per-architecture constants table
  (CU count, cache sizes, clocks, bandwidth, matrix-instruction throughput).
- **Workload families.** `model_t` selects `gemm` or `attention`. The attention
  model is routed through the GEMM `config_t` and `problem_t`. The Python attention
  selector accepts `kv_heads`, but the C++ record has no field for it.
- **Prediction.** The GEMM model (`src/origami/gemm.cpp`, about 2,900 lines)
  precomputes a launch context (grid, effective CU budget, occupancy, operand
  traffic, workgroup mapping), then estimates memory, compute, conversion,
  main-loop, epilogue and reduction costs, combining them with additions and
  maxima. Analytical cache hit-rate estimates use workgroup scheduling and access
  patterns. The attention model is a pipelined load / matrix-instruction / softmax
  / store estimate with fixed constants (two workgroups per CU, a factor of eight).
  A more detailed TensileLite simulator, Formocast, is the `simulation` mode.
- **Output and ranking.** The result is `prediction_result_t {double latency;
  config_t config;}`, latency in cycles. An infeasible candidate is reported as
  maximum latency rather than a separate status. Ranking is a stable sort with a
  near-best threshold and arithmetic-intensity / occupancy tie-breaks. A
  candidate's cost can depend on the rest of the candidate set: ranking scans for
  non-temporal cache-hint alternatives first.
- **Calibration.** Empirical coefficients, architecture tables and a
  hand-optimized-kernel table live in `heuristics.cpp`. Environment variables
  (`ANALYTICAL_GEMM_HEURISTICS` and related) alter behavior.
- **No explicit model representation.** There is no expression tree, task graph or
  symbolic algebra in the library. The critical-path structure described in the
  meeting is written directly as C++ arithmetic. Hardware and configuration are
  runtime values, not compile-time constants.
- **Consumers.** hipBLASLt's TensileLite and rocRoller backends call it from C++.
  The Python package exposes model functions and PyTorch-oriented
  `OrigamiMatmulSelector` / `OrigamiAttentionSelector` classes.
- **Tests.** About 147 C++ test cases, 103 Python test functions, and ranking
  regression baselines for seven GPU architectures covering about 200 shapes.
- **Known defects from a prior static review** (not new findings): unvalidated
  inputs reach divisions; attention passes an L2 capacity already in bytes
  through `* 1024`; rejection is encoded as a numeric score.

## B. Developer statements and aspirations (from the transcript)

Origin and objective (Ryan):
- Origami began because new kernel parameters (Stream-K) could only be adopted if
  someone spent tuning effort on them; selection required exhaustive tuning (0:19).
- "Our goal is to rank": an analytical model whose goal is to be a good heuristic,
  not the most accurate runtime predictor (0:19).
- Cost is computed in cycles to stay independent of DVFS (dynamic voltage and
  frequency scaling). A previous attempt to predict power, then frequency, then
  throughput was abandoned (7:23). Energy-per-result could matter to some customers.
- "Cost" is conceptually separate from cycles; how cost is computed from the
  symbols could be a configuration point (9:04). Risk / confidence of a prediction
  is a possible second criterion (6:18).

Structure and generality:
- Every model decomposes into problem, config and hardware (1:50). The algorithm
  (GEMM) is implicitly fixed: loops and schedule unrolling are hard-coded for
  accuracy and speed at the cost of versatility (11:58).
- Triton and hipBLASLt share the GEMM schedule, so one model serves both unless
  specialized; flags turn backend specialization off. `target_t` adds the notion
  that a backend changes the algorithm and therefore the model (28:24).
- Different users hold different inputs fixed: hipBLASLt varies config, a model
  designer might vary transpose, a chip architect might vary memory bandwidth
  ("is bandwidth my binding constraint?"). Ryan frames this as a single-source
  longest path through a dependency graph (28:24).
- The three inputs map to when information becomes known: hardware at
  manufacture, config at kernel compile time (runtime for Triton), problem at
  call time (39:41).

Compile time versus runtime:
- Ryan's hypothesis: in hipBLASLt both config and hardware could be compile-time
  constants, leaving only the problem symbolic, which "could speed it up a lot."
  He is unaware of any profiling (34:35). An earlier Origami design was a
  template-metaprogramming library for arbitrary hardware structures.
- TorchInductor reportedly calls Origami during graph compilation, where problem,
  device and candidate configs are all known; there Origami reduces graph
  compile/autotune time rather than runtime (39:41-42:02). Not locally verified.

Uncertainty, sensitivity and risk:
- Higher-fidelity modeling raises confidence but costs evaluation time (14:46).
- One-at-a-time sensitivity fails because parameters are coupled: block N
  affects block M, block K affects both and StaggerU (14:46).
- Risk is framed from quantitative finance: something like a Sharpe ratio of gain
  on important workload categories versus regression probability on unimportant
  ones. One heuristic change can affect every problem size, so regression testing
  prioritizes business-important sizes (17:54-19:24).
- David raised quadrature-based sampling (Gauss-Legendre) as used in UQ/SA;
  Ryan connected it to choosing tuning grids (19:33-21:26).
- Ryan's information-density spectrum: exact-size matching and grid tuning store
  data; ML models encode data into weights; Origami encodes understanding by hand.
  "Origami scales in understanding; ML scales in data" - dense but harder to work
  on (21:26-24:41).

Modeling content:
- First principles: block size sets the load-to-compute ratio per tile; every
  memory level has its own arithmetic intensity determined by reuse; about ten
  competing rooflines, find the binding one (25:09).
- Operations needed: multiply, modulo, many adds and maxes (45:38).
- The model is a critical path through a hierarchical, recursively refinable
  task hypergraph: kernel launch latency, fork into compute and memory, device
  sync; memory refines into L2 / MALL / HBM levels; finest level is one fork/join
  per K iteration with a data dependency between iterations. The graph's structure
  itself depends on the config. Fidelity should be selectable: "I want the ability
  to express that graph, but I don't always need that fidelity" - described as
  lowering (45:38-47:11, 57:38-1:04:47).
- The binding constraint changes with zoom level: "slow" to PyTorch, memory-bound
  in a kernel roofline, L2-bound in Origami, and workgroup-mapping-bound one level
  further (1:03:07). Balance matters because it raises functional-unit
  utilization (1:04:47).

Ownership and authoring:
- Attention reused GEMM `config_t` to avoid breaking hipBLASLt and to keep one
  `select_config` entry point (37:52-39:41).
- The library that owns an algorithm should own its heuristic; Origami would
  supply efficient built-in models for GEMM / attention and a DSL for others to
  express symbolic cost equations - "static analysis of GPU programs" (43:02-44:15).
- Ryan has a Python DSL prototype that can describe fused kernels, including
  producer-consumer and fused communication kernels (megakernels). The long-term
  idea: Origami becomes the cost model for a PyTorch-level graph compiler doing
  multi-kernel fusion decisions (1:06:11-1:08:39). The branch has not been seen.
- David mentioned LLVM's target cost models as a possible mental model (1:07:42).

## C. Earlier design proposals (David's notes, 2026-10-01/02; predate the meeting)

These are proposals, not decisions. Separate workload description, launch plan,
prediction, and ranking policy; return results that carry validity and rejection
reasons; keep calibration as versioned data with a resolver; use named adapters
and explicit model objects for extension, deferring `tag_invoke`; use
Iglberger-style type erasure (combine a concrete model with a strategy at
construction, then erase) so callers get one value interface while the compiler
optimizes inside each model; specialize only where information is known and
measure CPU selection time, build time and binary size before adopting it;
evaluate selection regret relative to the best measured candidate rather than
absolute prediction error. Expression templates were judged unmotivated for the
ranking path; an ordinary expression tree may suit runtime-supplied structure.

## D. Unknowns

No CPU selection-time profile exists that the participants know of. Ryan's DSL,
the TorchInductor integration, and any accuracy or regret numbers have not been
inspected. The meeting slides and drawings are not available.
