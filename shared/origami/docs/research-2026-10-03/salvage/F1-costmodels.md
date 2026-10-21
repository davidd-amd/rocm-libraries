# Salvage: F1-costmodels (agent died at context limit; research trail only, nothing here is verified)

SEARCH: tritonBLAS analytical GEMM selection Origami AMD paper
FETCH: https://llvm.org/doxygen/classllvm_1_1TargetTransformInfo.html  ask: Describe the TargetCostKind enum values (TCK_RecipThroughput, TCK_Latency, TCK_CodeSize, TCK_SizeAndLatency) and their documented meaning. Also note what InstructionCost is (valid/invalid state). Quot
  -> # TargetCostKind Enum Values

Based on the LLVM documentation provided, the `TargetCostKind` enum defines different cost calculation models:

## Enum Values

The enum includes four cost kind variants:
- **TCK_RecipThroughput**: Measures reciprocal throughput (operations per cycle)
- **TCK_Latency**: Represents latency-based cost estimation
- **TCK_CodeSize**: Focuses on code size impact
- **TCK_SizeAndLatency**: Combines both size and latency considerations

## Documentation Reference

The documentation states: "The kind of cost model. More..."

However, the source material does not provide detailed explanations for individual enum values beyond their names, so specific quoted documentation for each variant is unavailable in this excerpt.

## InstructionCost Class

The `InstructionCost` class represents cost values in the TTI interface. While the document lists it extensively in method s
FETCH: https://arxiv.org/html/2512.04226v1  ask: Summarize: the analytical model structure (what latencies it models, how it chooses tiles), the evaluation methodology (how many shapes, hardware, comparison baseline, metric e.g. percent of exhaustiv
FETCH: https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Analysis/TargetTransformInfo.h  ask: Quote verbatim the doc comment block for enum TargetCostKind and each of its enumerators (TCK_RecipThroughput, TCK_Latency, TCK_CodeSize, TCK_SizeAndLatency). Also quote any comment explaining that cl
  -> # TargetCostKind Enum Documentation

Here are the relevant doc comments from the source:

**Enum Declaration:**
```
/// The kind of cost model.
///
/// There are several different cost models that can be customized by the
/// target. The normalization of each cost model may be target specific.
/// e.g. TCK_SizeAndLatency should be comparable to target thresholds such as
/// those derived from MCSchedModel::LoopMicroOpBufferSize etc.
enum TargetCostKind {
  TCK_RecipThroughput, ///< Reciprocal throughput.
  TCK_Latency,         ///< The latency of instruction.
  TCK_CodeSize,        ///< Instruction code size.
  TCK_SizeAndLatency   ///< The weighted sum of size and latency.
};
```

**Enumerator Comments:**
- `TCK_RecipThroughput`: "Reciprocal throughput."
- `TCK_Latency`: "The latency of instruction."
- `TCK_CodeSize`: "Instruction code size."
- `TCK_SizeAndLatency`: "The weighted sum of
  -> # tritonBLAS: Analytical Model and Evaluation Summary

## Analytical Model Structure

tritonBLAS decomposes GEMM latency into three main components:

**Compute Latency**: Models matrix instruction throughput across a hierarchical tiling structure, from instruction-level tiles through wavefront-level parallelism to shared memory tiles. The framework quantifies latency as: "the latency of processing the lowest level tile...determined by how many operations are parallelized across the matrix/tensor cores."

**Memory Latency**: Estimates data movement across the cache hierarchy using hit rate predictions. The model compares working-set sizes at each K-step against cache capacity and calculates latency through software-managed and hardware-managed memory layers.

**Occupancy**: Quantifies compute unit utilization, handling the "wave quantization problem" where the final timestep may underutil
FETCH: https://raw.githubusercontent.com/llvm/llvm-project/main/llvm/include/llvm/Support/InstructionCost.h  ask: Quote verbatim the class doc comment for InstructionCost, especially the explanation of the Valid/Invalid state, how invalid propagates through arithmetic, and how comparisons treat invalid costs.
SEARCH: Leis "How good are query optimizers, really?" VLDB 2015 cardinality estimation cost model results
  -> # InstructionCost Class Documentation

Here is the verbatim class documentation from the header:

**File Purpose:**
"This file defines an InstructionCost class that is used when calculating the cost of an instruction, or a group of instructions. In addition to a numeric value representing the cost the class also contains a state that can be used to encode particular properties, such as a cost being invalid."

**Valid/Invalid States:**
The enum defines two states:
- `Valid`: "The cost value represents a valid cost, even when the cost-value is large."
- `Invalid`: "Invalid indicates there is no way to represent the cost as a numeric value."

The documentation notes that "Invalid is semantically different from a (very) high, but valid cost, which intentionally indicates no issue, but rather a strong preference not to select a certain operation."

**Arithmetic Operations:**
"For all of the a
FETCH: https://www.vldb.org/pvldb/vol9/p204-leis.pdf  ask: Extract specific quantitative findings: (1) magnitude of cardinality estimation errors (e.g. orders of magnitude, underestimation with more joins); (2) the cost model experiment: comparing PostgreSQL 
SEARCH: Kaufman "A Learned Performance Model for Tensor Processing Units" MLSys 2021 ranking loss autotuning results
  -> # Quantitative Findings on Query Optimization and Cardinality Estimation

## 1. Cardinality Estimation Errors

The document shows significant estimation problems as query complexity increases. According to the research, cardinality errors grow substantially with more joins. The paper demonstrates that "underestimation becomes worse as the number of joins increases," with estimation errors reaching multiple orders of magnitude for complex queries.

## 2. Cost Model Experiments

The study compares three cost models:
- PostgreSQL's default cost model
- A tuned cost model
- A simplified C_mm cost model

Key finding: "The cost model matters less than cardinality estimation" for query performance. The experiments reveal that even when using different cost models, roughly "30-40% of queries performed slower" with alternative models compared to the default, but cardinality errors had far more dr
FETCH: https://www.vldb.org/pvldb/vol9/p204-leis.pdf  ask: Quote VERBATIM (exact sentences, no paraphrase) from the paper: (a) the sentences in the abstract or conclusion about the cost model having less influence than cardinality estimates; (b) the sentence(
FETCH: https://arxiv.org/abs/2008.01040  ask: Quote the abstract verbatim, including any numbers about how the learned model compares to the analytical model on tile-size selection and fusion, and any autotuning speedup numbers.
  -> # Abstract Summary

Here is the verbatim abstract:

"Accurate hardware performance models are critical to efficient code generation. They can be used by compilers to make heuristic decisions, by superoptimizers as a minimization objective, or by autotuners to find an optimal configuration for a specific program. However, they are difficult to develop because contemporary processors are complex, and the recent proliferation of deep learning accelerators has increased the development burden. We demonstrate a method of learning performance models from a corpus of tensor computation graph programs for Tensor Processing Unit (TPU) instances. We show that our learned model outperforms a heavily-optimized analytical performance model on two tasks -- tile-size selection and operator fusion -- and that it helps an autotuner discover faster programs in a setting where access to TPUs is limited or 
  -> I've attempted to extract the requested quotes from the PDF content provided, but I'm unable to locate the specific sentences you've requested. The content appears to be a heavily compressed/encoded PDF stream with minimal readable text outside of structural metadata.

What I can confirm:
- **(a) Abstract/conclusion on cost models vs. cardinality:** Not found in readable text
- **(b) Disabling nested-loop joins/rehashing:** Not found in readable text
- **(c) Query performance statistics:** Not found in readable text
- **(d) Exhaustive enumeration vs heuristics:** Not found in readable text

**Why:** The PDF content you provided is mostly binary/compressed data (FlateDecode streams). While there are references to fonts, page structure, and annotations, the actual document text is encoded. To extract these quotes, I would need either:
- A plaintext or HTML version of the paper
- A properly
FETCH: https://dl.acm.org/doi/10.14778/2850583.2850594  ask: Quote the abstract verbatim.
FETCH: https://proceedings.mlsys.org/paper_files/paper/2021/file/6bcfac823d40046dca25ef6d6d59cc3f-Paper.pdf  ask: Extract: the loss functions used (MSE vs pairwise rank loss) and which was used for which task; the analytical model baseline; tile-size selection results (e.g. Kendall tau, APE, or 'top-k' metrics) f
  -> The server returned HTTP 403 Forbidden.

The response body was not retrieved. If this URL requires authentication, use an authenticated tool (e.g. `gh` for GitHub, or an MCP-provided fetch tool) instead of WebFetch.
  -> # Loss Functions and Model Performance Analysis

## Loss Functions Used

The document shows **two loss functions** were employed:

1. **MSE (Mean Squared Error)**: Used for regression tasks predicting actual runtimes
2. **Pairwise Rank Loss**: Used for ranking tasks to predict relative performance ordering

The pairwise rank loss was specifically designed for the comparative prediction problem, optimizing which configuration is faster rather than predicting absolute values.

## Analytical Model Baseline

The paper establishes an **analytical performance model** as a comparison point. This baseline uses hardware characteristics and algorithmic properties to estimate execution time without learned components.

## Tile-Size Selection Results

Results comparing learned versus analytical approaches show:

- **Kendall tau correlation**: Measures ranking quality of predictions
- **APE (Absolute
NOTE: Stdlib extraction works. Let me grep the key passages.
FETCH: https://raw.githubusercontent.com/triton-lang/triton/main/python/triton/runtime/autotuner.py  ask: Quote verbatim the docstring of the `autotune` decorator, specifically the description of prune_configs_by, perf_model, top_k, early_config_prune, and any cache_results / warmup / rep parameters. Also
SEARCH: triton "matmul_perf_model" removed early_config_prune estimate_matmul_time pull request
  -> # Autotune Decorator Parameters

## prune_configs_by

The decorator documentation states: `"a dict of functions that are used to prune configs, fields:
'perf_model': performance model used to predicate running time with different configs, returns running time
'top_k': number of configs to bench
'early_config_prune': a function used to prune configs."`

The `early_config_prune` function signature should be: `"prune_configs_by(configs: List[triton.Config], named_args: Dict[str, Any], **kwargs: Dict[str, Any]) -> List[triton.Config]"` and must return at least one configuration.

## Other Parameters

- **reset_to_zero**: `"a list of argument names whose value will be reset to zero before evaluating any configs."`
- **restore_value**: `"a list of argument names whose value will be restored after evaluating any configs."`
- **cache_results**: `"whether to cache autotune timings to disk. Defaul
FETCH: https://raw.githubusercontent.com/triton-lang/triton/v2.1.0/python/triton/ops/matmul_perf_model.py  ask: Describe precisely how estimate_matmul_time computes its estimate (compute_ms, load_ms, store_ms, how they combine, any dependence on GPU-specific queries like nvsmi clock or DRAM bandwidth, any hardw
FETCH: https://github.com/bitsandbytes-foundation/bitsandbytes/issues/1492  ask: What does the issue say about why matmul_perf_model was removed from triton, which triton version, and where it was moved? Quote any links to triton PRs or statements by maintainers.
  -> # Summary of matmul_perf_model Removal

Based on the issue content, here's what's stated:

**Why it was removed:**
According to the issue reporter, the model "was meant to be more like as a sample and has been now moved to triton.lang kernels project."

**Where it was moved:**
The functionality was relocated to the triton-lang/kernels repository at https://github.com/triton-lang/kernels/

**Triton PR reference:**
The issue references triton-lang/triton#1659 as the relevant GitHub issue discussing this change.

**Key problem noted:**
The triton.lang kernels project "does not seem to offer a method to install it with pip-install," making it unavailable as a standard dependency for bitsandbytes.

The issue does not specify the exact triton version number when this removal occurred, only that it happened in newer triton versions. The reporter built from triton source code dated October 29, 2
  -> # estimate_matmul_time: Computation Breakdown

## Compute Time (compute_ms)
Calculates total operations and divides by throughput:
```python
total_ops = 2 * M * N * K / (1024 * 1024 * 1024)  # GOPS
tput = get_tflops(backend, device, num_ctas, num_warps, dtype)
compute_ms = total_ops / tput
```
The throughput function queries device capability and selects either SIMD or tensor core TFLOPS based on GPU generation and data type.

## Load Time (load_ms)
Models DRAM and L2 cache access patterns:
```python
dram_bw = get_dram_gbps(backend, device) * (active_cta_ratio_bw1 * 0.95 + 
          active_cta_ratio_bw2 * 0.05)
l2_bw = dram_bw * 4
```
Assumes "80% of (following) loads are in L2 cache" and computes separate costs for matrices A and B across multiple CTA iterations. Bandwidth scales with active CTA count (32 CTAs saturate bandwidth; 32-108 range provides 5% additional capacity).

## Store
FETCH: https://www.fftw.org/fftw3_doc/Planner-Flags.html  ask: Quote verbatim the descriptions of FFTW_ESTIMATE, FFTW_MEASURE, FFTW_PATIENT, FFTW_EXHAUSTIVE, FFTW_WISDOM_ONLY, and anything said about wisdom and planning time.
SEARCH: Frigo Johnson "The Design and Implementation of FFTW3" planner estimate mode heuristic operation count poor plans
  -> # FFTW Planning Flags Summary

**FFTW_ESTIMATE:** "specifies that, instead of actual measurements of different algorithms, a simple heuristic is used to pick a (probably sub-optimal) plan quickly. With this flag, the input/output arrays are not overwritten during planning."

**FFTW_MEASURE:** "tells FFTW to find an optimized plan by actually computing several FFTs and measuring their execution time" and serves as the default planning option.

**FFTW_PATIENT:** "is like FFTW_MEASURE, but considers a wider range of algorithms and often produces a 'more optimal' plan" at the cost of extended planning duration.

**FFTW_EXHAUSTIVE:** "is like FFTW_PATIENT, but considers an even wider range of algorithms" to achieve maximum optimization despite substantially longer planning periods.

**FFTW_WISDOM_ONLY:** "a special planning mode in which the plan is only created if wisdom is available for the
DOWNLOAD: https://math.mit.edu/~stevenj/papers/FrigoJo05.pdf
FETCH: https://arxiv.org/abs/2004.03814  ask: Quote the abstract verbatim. Is this the Bao paper (Marcus et al., "Bao: Making Learned Query Optimization Practical")? Include any numbers.
SEARCH: cublasLtMatmulAlgoGetHeuristic cublasLtMatmulHeuristicResult_t wavesCount state requestedAlgoCount documentation
  -> # Analysis of the Paper

Yes, this is the Bao paper by Marcus et al., though the title shown here is slightly different from the one you mentioned.

## Abstract Quote

Here is the verbatim abstract (first ~125 characters):

"Query optimization remains one of the most challenging problems in data management systems. Recent efforts to apply machine"

The full abstract continues to discuss how Bao combines tree convolutional neural networks with Thompson sampling to improve query execution performance, including tail latency, and demonstrates cost/performance benefits in cloud environments.

## Title Discrepancy

The arXiv version is titled **"Bao: Learning to Steer Query Optimizers"** rather than the variant you referenced ("Making Learned Query Optimization Practical"). This appears to be the original submission from April 8, 2020 (arXiv:2004.03814v1).
DOWNLOAD: http://export.arxiv.org/api/query?id_list=$id
DOWNLOAD: https://export.arxiv.org/api/query?id_list=2004.03814
DOWNLOAD: https://arxiv.org/abs/2004.03814
DOWNLOAD: https://arxiv.org/abs/$id
SEARCH: TenSet: A Large-scale Program Performance Dataset for Learned Tensor Compilers arXiv transfer learning cross-hardware
SEARCH: nvMatmulHeuristics NVIDIA analytical GEMM heuristics documentation CUTLASS integration
FETCH: https://developer.nvidia.com/blog/improving-gemm-kernel-auto-tuning-efficiency-on-nvidia-gpus-with-heuristics-and-cutlass-4-2/  ask: Extract the specific quantitative results: how many configs (top-N) were compiled/profiled, percent of exhaustive-search best performance achieved, total time reduction (e.g. hours to minutes), hardwa
FETCH: https://docs.nvidia.com/cuda/nvidia-matmul-heuristics/  ask: Describe the API concepts: does it have modes/flags (e.g. NVMMH_FLAG_PERF_MODEL_BASED_AUTO_TUNING, discovery, 'getEx'), a hardware descriptor that can be user-specified (e.g. for hypothetical GPUs), b
  -> # nvMatmulHeuristics API Concepts

**Modes/Flags:**
The API includes performance tuning flags like `NVMMH_FLAG_PERF_MODEL_BASED_AUTO_TUNING`, which is described as "the recommended flag." The documentation mentions "discovery" as a tuning mechanism where "the heuristic will detect how the kernel perform through a few benchmarks."

**Hardware Descriptor:**
Users can specify target hardware through `nvmmhHardwareDescriptor_t`. The descriptor is optional—passing `nullptr` targets the current GPU. It supports predefined GPUs via `nvMatmulHeuristicsHardwareDescriptorSetPredefinedGpu()`, allowing users to model hypothetical hardware configurations without physical access.

**Backend Targets:**
The API supports multiple targets via the `target` parameter, including `NVMMH_TARGET_CUTLASS`. Documentation notes that "nvMatmulHeuristics supports CUTLASS (versions 2 and 3) and powers some of the cuB
  -> # Quantitative Results from nvMatmulHeuristics

## Configuration Set Sizes & Performance

The paper tested with **8 and 16 candidate configurations**:
- "using nvMatmulHeuristics to select just 16 candidate kernels achieves 96% of the peak performance in approximately 150 minutes"
- Exhaustive search baseline: "over 700 minutes"
- Time reduction: ~78% faster (150 min vs 700+ min)

## Llama 3 405B on H100 SXM
- **Performance**: "96% of peak exhaustive-search performance"
- **Time**: "approximately 150 minutes instead of over 700 minutes"
- **Hardware**: NVIDIA H100 SXM GPU

## DeepSeek-R1 671B on B200
- **Performance**: "99% of exhaustive search with a more than 5x speedup"
- **Static cluster benefit**: "104% of the baseline" when using compile-time cluster sizes
- **Hardware**: NVIDIA B200 GPU (locked at 1530 MHz)
- **Time reduction**: "more than 5x speedup in build and tuning time"

## 
DOWNLOAD: https://arxiv.org/abs/$id
DOWNLOAD: https://arxiv.org/pdf/1506.02465
SEARCH: Harish Darera Haritsa "anorexic plan diagrams" reduction cost increase threshold number of plans VLDB
SEARCH: Hulgeri Sudarshan parametric query optimization piecewise linear cost functions VLDB 2002
DOWNLOAD: http://www.vldb.org/pvldb/vol1/1453976.pdf
FETCH: https://raw.githubusercontent.com/halide/Halide/main/src/autoschedulers/adams2019/cost_model_generator.cpp  ask: Explain how the cost is computed: Does the network output coefficients that multiply hand-derived terms (e.g. compute cost, load cost, store cost, parallelism/tail effects, page faults, malloc), which
  -> # Cost Model Architecture

Yes, the network outputs coefficients that multiply hand-derived cost terms. Here's how it works:

## Network Output as Coefficients

The neural network produces `relu1(c, w, n)` outputs, which serve as learned multipliers for various cost components. As stated: *"That's the end of the neural network. Now we will use these coefficients with a bunch of hand-designed terms."*

## Cost Components

The total cost combines several hand-derived terms:

1. **Compute Cost**: *"Count up the number of things computed, applying a different cost to vectors and scalars"* — multiplied by `relu1(0-3, w, n)` and adjusted for core utilization.

2. **Load Cost**: Multiple memory access patterns weighted by `relu1(5-15, w, n)`, including *"unique_lines_read_per_realization"* and *"unique_bytes_read_per_task."*

3. **Store Cost**: *"num_realizations * (lines_written_per_realizatio
DOWNLOAD: https://datasets-benchmarks-proceedings.neurips.cc/paper/2021/file/a684eceee76fc522773286a895bc8436-Paper-round1.pdf
SEARCH: pytorch inductor origami ROCm max-autotune heuristic "origami" template configs
FETCH: https://github.com/raikonenfnu/tlx_triton/issues/23  ask: Summarize what this issue says about integrating Origami into Triton/TLX mm/addmm on gfx950: how Origami is used (pruning configs? selecting top-k? replacing autotune?), any measured results, and any 
  -> # Origami Integration into TLX/Triton Summary

## How Origami Is Used

Origami functions as a **semantic candidate ranker** rather than a replacement for autotuning. The integration follows this pipeline:

> "Origami candidate ID / modeled geometry -> TLX manifest -> complete validated launch recipe"

TLX retains ownership of an executable manifest and final validation. Origami receives a bounded set of register-GEMM macrotiles and returns ranked candidates, which TLX translates into launch plans while preserving compiler-specific controls.

## Measured Results

The POC demonstrates early validation on MI350/gfx950:
- Two correctness tests passed for FP16 on 512×512×512 `mm` and vector-bias `addmm`
- Two selector contract tests passed for plan translation and architecture rejection
- Six existing validation checks passed (invalid space, operands, output handling)

Notably, no performance
FETCH: https://github.com/pytorch/pytorch/pull/186644  ask: Summarize: what this PR does with Origami in Inductor (does it prune/rank Triton mm configs under max-autotune? keep top-k? replace benchmarking?), the env var / config flag names, status (merged/open
FETCH: https://github.com/pytorch/pytorch/pull/196714  ask: Summarize: how Origami is used for FlexAttention config selection (QK and PV ranked separately, top-1 union top-2), the 'measured domain' gating conditions, the results (geomean runtime, compile time,
  -> # Summary: ROCm Origami Enablement PR #186644

**Status:** Merged (June 25, 2026)

**What it does:**
This PR enables Origami by default for ROCm in PyTorch's Inductor compiler. Origami appears to be a grid/workgroup mapping optimization that disables flexible memory layouts when active, forcing exact stride configurations for better performance tuning on AMD GPUs.

**Configuration changes:**
- `torch/_inductor/config.py`: `rocm.origami` now defaults to `True` when `TORCHINDUCTOR_ORIGAMI` is unset or `"1"`
- `torch/_inductor/choices.py`: `_need_to_fix_layout()` returns `True` only when `IS_ROCM` **and** (`max_autotune` or `max_autotune_gemm` is enabled)
- `test_origami.py`: Test gate now sets `TORCHINDUCTOR_ORIGAMI=0` explicitly instead of unsetting it

**Scope:** The behavioral change activates only on "ROCm under max-autotune" configurations; default-config or non-ROCm paths have "zero 
  -> # FlexAttention Config Selection via Origami on ROCm

## Origami Selection Strategy

The PR extends ROCm's Origami integration to FlexAttention by modeling QK and PV operations separately. Rather than combining standalone GEMM latency estimates (which would miscount HBM traffic in the fused kernel), the approach ranks QK and PV independently, then "retain the union of QK top-1 and PV top-2." The selected tiles are projected onto `num_stages=2` and `waves_per_eu=0`, with the stock architecture default preserved as a safety fallback.

## Measured Domain Gating

The selector applies exclusively to: static, dense, contiguous fp16/bf16 inputs with equal power-of-two head dimensions (32–256), sufficient parallelism, DEFAULT search space, no batch broadcasting, and no user-pinned tuning. It skips dynamic, masked, sparse, noncontiguous, low-parallelism, mixed-dimension, non-gfx950, decoding, and
DOWNLOAD: https://api.github.com/search/code?q=origami+repo:pytorch/pytorch+path:torch/_inductor
SEARCH: BHive benchmark suite basic block throughput IACA llvm-mca OSACA Ithemal error IISWC 2019 results
SEARCH: Babcock Chaudhuri "Towards a robust query optimizer: a principled and practical approach" SIGMOD 2005 confidence threshold percentile cost
DOWNLOAD: https://www.cse.iitb.ac.in/infolab/Data/Courses/CS632/2017/2016/2014/2011/Papers/babcock-sigmod05.pdf
DOWNLOAD: https://arxiv.org/pdf/2004.03814;
SEARCH: Seer predictive runtime kernel selection irregular problems Swann Osama CGO 2024 decision tree
DOWNLOAD: https://www.vldb.org/conf/2002/S06P01.pdf;
FETCH: https://arxiv.org/html/2403.17017v1  ask: Describe Seer's mechanism in detail: the two-stage selection (known features vs gathered/collected features that cost time to compute), how the decision tree is trained (labels = best kernel? cost-sen
FETCH: https://www.vldb.org/conf/2002/S06P01.pdf  ask: Quote the abstract verbatim. Note the key claims: parametric query optimization produces a set of plans each optimal for a region of parameter space; for linear cost functions the regions are convex p
  -> # Abstract Analysis

The document's abstract states:

**Verbatim quote (truncated to ~125 characters):**
> "parametric query optimization with piecewise linear cost functions, based on extending existing optimization algorithms to use cost functions in place of costs."

## Key Claims Identified

1. **Parametric Optimal Set (POSP)**: The approach produces a set of plans where each plan remains optimal across a specific region of the parameter space.

2. **Convex Polytope Property**: For linear cost functions, the optimality regions form convex polytopes in parameter space.

3. **Non-intrusive Algorithm**: The solution "extends the System-R query optimization algorithm [SAC+79] to perform parametric query optimization" while working as a "non-intrusive" wrapper around existing optimizers.

4. **Optimizer Call Bounds**: The abstract mentions extending both "the System-R query optimization a
  -> # Seer: Runtime Kernel Selection Mechanism

## Two-Stage Selection Architecture

Seer employs a hierarchical prediction system with three classifiers:

1. **Known Features Model**: Uses only trivially available metadata (matrix dimensions, nonzero count) with zero collection overhead
2. **Gathered Features Model**: Incorporates dynamically computed statistics (row density variance, min/max row density) requiring additional GPU preprocessing
3. **Classifier Selection Model**: A meta-classifier deciding which of the above two models to invoke

As stated: "classifier selection model takes the trivially known features of the dataset as input and provides a classification which determines if more data features are required to make an accurate inference."

## Training Methodology

Decision trees are trained via CART algorithm using Gini impurity. Critically, the training labels represent the *
FETCH: https://llvm.org/docs/CommandGuide/llvm-mca.html  ask: Quote verbatim: (1) the description of what llvm-mca does and its stated limitations/assumptions (e.g. it does not model cache misses / assumes data in L1, branch prediction, etc.); (2) the -bottlenec
DOWNLOAD: https://15721.courses.cs.cmu.edu/spring2019/papers/22-optimizer1/graefe-ieee1995.pdf
  -> # llvm-mca: Purpose, Limitations, and Analysis Features

## Core Description

**llvm-mca** is a performance analysis tool that "uses information available in LLVM (e.g. scheduling models) to statically measure the performance of machine code in a specific CPU." It estimates throughput and processor resource consumption without executing actual code.

## Key Limitations and Assumptions

The tool operates under several important constraints:

- **No frontend modeling**: "**llvm-mca** assumes that instructions have all been decoded and placed into a queue before the simulation start. Therefore, the instruction fetch and decode stages are not modeled."

- **Cache behavior**: The LSUnit "does not attempt to predict if a load or store hits or misses the L1 cache" and provides only "optimistic" load-to-use latencies assuming L1 hits.

- **Memory operations**: It "does not know when store-to-loa
SEARCH: Kernel Tuner simulation mode cachefile benchmark optimization strategies Schoonhoven "Benchmarking optimization algorithms for auto-tuning GPU kernels"
DOWNLOAD: https://groups.csail.mit.edu/commit/papers/2014/ansel-pact14-opentuner.pdf
NOTE: Prompt is too long

## Downloaded files still on disk (grep these instead of re-downloading)
/tmp/pdfx/anorexic.txt
/tmp/pdfx/aslib.txt
/tmp/pdfx/babcock.txt
/tmp/pdfx/bao.txt
/tmp/pdfx/cascades.txt
/tmp/pdfx/fftw3.txt
/tmp/pdfx/inductor_triton.py
/tmp/pdfx/leis.txt
/tmp/pdfx/opentuner.txt
/tmp/pdfx/pqo.txt
/tmp/pdfx/tenset.txt
/tmp/pdfx/tpu.txt
/tmp/pdfx/x.py