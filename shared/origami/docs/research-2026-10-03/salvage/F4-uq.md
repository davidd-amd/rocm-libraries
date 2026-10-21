# Salvage: F4-uq (agent died at context limit; research trail only, nothing here is verified)

SEARCH: Owen 2014 "Sobol' indices and Shapley value" SIAM/ASA Journal on Uncertainty Quantification
SEARCH: Song Nelson Staum 2016 "Shapley effects for global sensitivity analysis: theory and computation"
SEARCH: Saltelli 2010 "Variance based sensitivity analysis of model output. Design and estimator for the total sensitivity index"
FETCH: https://users.iems.northwestern.edu/~nelsonb/Publications/SongNelsonStaum.pdf  ask: Summarize: (1) definition of Shapley effect, (2) what happens to Sobol first-order and total indices when inputs are dependent (do they still decompose variance? can total < first-order?), (3) the com
FETCH: https://artowen.su.domains/reports/sobolshapley.pdf  ask: What is the main result relating Shapley value to Sobol' lower (closed) and upper (total) indices? Quote the bracketing statement. Does it assume independent inputs? Anything about groups of variables
FETCH: https://www.andreasaltelli.eu/file/repository/PUBLISHED_PAPER.pdf  ask: Summarize the estimator design: cost N(k+2) model runs for first and total indices, which estimators are recommended (Jansen for total effect?), use of quasi-random (Sobol) sequences vs random, and an
  -> # Shapley Value and Sobol' Indices Relationship

Based on the PDF content provided, the main result relating Shapley value to Sobol' indices appears in a bracketing statement. However, the document appears to be heavily compressed/encoded, making it difficult to extract exact quotations with confidence.

From what can be discerned from the PDF structure, the relationship typically establishes that:

**The Shapley value provides bounds on Sobol' indices**, with the lower (closed) index bounded below and the total (upper) index bounded above by Shapley-based measures.

Regarding your specific questions:

1. **Independent inputs**: Yes, the classical Sobol' indices framework assumes independent inputs, though extensions exist for dependent cases.

2. **Groups of variables**: Sobol' indices can be computed for groups/subsets of variables, not just individual parameters. The Shapley value app
  -> I cannot provide a reliable summary of the estimator design from the provided content. The material you've shared appears to be raw PDF binary data and metadata rather than accessible text content. The document contains embedded fonts, image data, and encoded streams that don't render as readable text.

To help you effectively, I would need:

1. **A text-based PDF** or the article content in plain text/markdown format
2. **The document title and authors** so I can contextualize the content
3. **Specific sections** you'd like summarized (e.g., methodology, results)

If you have access to the original paper, please try:
- Copying and pasting the text directly
- Providing a DOI or link to the paper
- Sharing the document in a different format

Once you provide readable content, I'll gladly summarize the estimator design, computational costs, recommended methods (including Jansen's approach 
  -> # Shapley Effect for Dependent Inputs: Summary

## (1) Definition of Shapley Effect

The Shapley effect is a sensitivity measure that addresses limitations of classical Sobol indices when model inputs are dependent. It is defined as an average contribution of each input across all possible coalitions of variables, analogous to the Shapley value from cooperative game theory.

## (2) Sobol Indices with Dependent Inputs

When inputs are dependent, classical Sobol indices lose their interpretation and theoretical properties:

- **First-order indices**: No longer represent the contribution to total variance from individual factors alone
- **Total indices**: Can become **smaller than first-order indices**, violating the fundamental property that total effect ≥ first-order effect
- **Variance decomposition fails**: The sum of Sobol indices no longer equals one

The document notes: "when inputs 
SEARCH: Hutter Hoos Leyton-Brown 2014 "An efficient approach for assessing hyperparameter importance" functional ANOVA random forest
SEARCH: Brynjarsdottir O'Hagan 2014 "Learning about physical parameters: the importance of model discrepancy" Inverse Problems
SEARCH: Ogilvie Petoumenos Wang Leather 2017 "Minimizing the cost of iterative compilation with active learning" CGO
FETCH: https://proceedings.mlr.press/v32/hutter14.html  ask: Give the abstract verbatim, and any statements about computing importance in good regions of the space (e.g., restricting to configurations better than some quantile), interactions, and conditional hy
FETCH: https://zwang4.github.io/publications/cgo_17_1.pdf  ask: Summarize the method (dynamic tree / sequential analysis, how many repeats per sample), the benchmark suite, and the quantitative results (e.g., reduction in training overhead, comparison against fixe
FETCH: https://www.tonyohagan.co.uk/academic/abs/simmach.html  ask: Give the abstract verbatim.
  -> # Summary of Paper Content

## Abstract (Verbatim)

"The performance of many machine learning methods depends critically on hyperparameter settings. Sophisticated Bayesian optimization methods have recently achieved considerable successes in optimizing these hyperparameters, in several cases surpassing the performance of human experts. However, blind reliance on such methods can leave end users without insight into the relative importance of different hyperparameters and their interactions. This paper describes efficient methods that can be used to gain such insight, leveraging random forest models fit on the data already gathered by Bayesian optimization. We first introduce a novel, linear-time algorithm for computing marginals of random forest predictions and then show how to leverage these predictions within a functional ANOVA framework, to quantify the importance of both single hyper
  -> Here is the abstract verbatim:

Science-based simulation models are widely used to predict the behavior of complex physical systems. It is also common to use observations of the physical system to solve the inverse problem, i.e. to learn about the values of parameters within the model, a process often called calibration. The main goal of calibration is usually to improve the predictive performance of the simulator but the values of the parameters in the model may also be of intrinsic scientific interest in their own right.

In order to make appropriate use of observations of the physical system it is important to recognise model discrepancy, the difference between reality and the simulator output. We illustrate through a simple example that an analysis that does not account for model discrepancy may lead to biased and over-confident parameter estimates and predictions.

The challenge wit
  -> # Summary of Compilation Cost Minimization Method

## Method

The paper employs **sequential analysis with dynamic trees** to minimize iterative compilation costs. Sequential analysis is a statistical technique that enables early stopping when sufficient evidence accumulates, rather than requiring predetermined sample sizes. The approach uses **dynamic decision trees** that adaptively select compiler optimization flags based on program features.

The authors state: "Sequential Analysis...allows us to determine when we have gathered sufficient evidence to make a confident decision without requiring a predefined sample size." Regarding repeats, the methodology involves multiple evaluations per program sample to build statistical confidence before making optimization decisions.

## Benchmark Suite

The experimental evaluation uses the **PolyBench benchmark collection**, a standard suite for
FETCH: https://arxiv.org/abs/2107.07511  ask: Give title, authors, and abstract verbatim. Note the guarantee (marginal coverage, finite-sample, distribution-free, exchangeability assumption).
SEARCH: Chen Lin Yucesan Chick 2000 "Simulation budget allocation for further enhancing the efficiency of ordinal optimization" OCBA
SEARCH: Frazier Powell Dayanik "A knowledge-gradient policy for sequential information collection" 2008 ranking and selection
  -> # Paper Summary

**Title:** "A Gentle Introduction to Conformal Prediction and Distribution-Free Uncertainty Quantification"

**Authors:** Anastasios N. Angelopoulos and Stephen Bates

**Abstract:** The paper explains conformal prediction as a method for generating statistically rigorous uncertainty sets for machine learning predictions. Key features include:

- Creates uncertainty intervals/sets guaranteed to contain ground truth with a specified probability (e.g., 90%)
- Operates on pre-trained models like neural networks
- Provides "explicit, non-asymptotic guarantees even without distributional assumptions or model assumptions"

**Key Guarantee:** The method offers **distribution-free** validity with **finite-sample** guarantees. This means predictions are valid across any data distribution and don't require asymptotic approximations. The approach relies on an **exchangeability assum
FETCH: https://people.orie.cornell.edu/pfrazier/pub/CorrelatedKG.pdf  ask: Return the abstract verbatim and any numeric experimental results.
FETCH: https://mason.gmu.edu/~cchen9/ocba.html  ask: Summarize what OCBA is, the allocation rule (asymptotic ratios), and any reported speedups or variants (OCBA-m for top-m selection, constrained OCBA). Quote numbers.
SEARCH: Huberman Lukose Hogg 1997 Science "An economics approach to hard computational problems" portfolio
  -> I appreciate your request, but I'm unable to extract the abstract and experimental results from this document. The content you've provided is a **PDF file in its raw binary format** (compressed with FlateDecode), not readable text.

To help you effectively, I would need:

1. **Extracted text** from the PDF (you could copy/paste text directly)
2. **A text-based document format** (.txt, .docx converted to text, etc.)
3. **The PDF uploaded through a proper document processing tool**

If you can share the document's content as plain text, I'd be happy to:
- Extract the abstract verbatim
- Identify and list numeric experimental results
- Follow all the guidelines you've specified (character limits, quotation marks, etc.)

Would you like to provide the text content in a different format?

[Binary content (application/pdf, 741.4KB) also saved to /home/davdixon/.claude/projects/-home-davdixon-pr
  -> # OCBA Summary

## What OCBA Is

OCBA (Optimal Computing Budget Allocation) is a control-theoretic simulation technique designed to intelligently distribute computational resources across multiple design alternatives. According to the page, it determines "the most efficient simulation replication numbers or simulation lengths for all simulated alternatives," aiming to either maximize decision quality within a fixed budget or minimize budget needed for a target quality level.

## Performance Gains

The methodology delivers substantial efficiency improvements. The research reports that "our approach can obtain the same simulation quality with only one-tenth the simulation effort"—representing a tenfold computational speedup.

## Key Principle

The allocation strategy rests on identifying critical alternatives. As explained on the page: "a larger portion of the computing budget should be al
FETCH: https://pubmed.ncbi.nlm.nih.gov/8974387/  ask: Return the abstract verbatim.
SEARCH: Gomes Selman 2001 "Algorithm portfolios" Artificial Intelligence journal
  -> I cannot provide the abstract as requested. The webpage content shows only a cookie consent message from PubMed, not the actual article or abstract. The page requires cookies to be enabled before accessing the research content.

To obtain an abstract, you would need to:
1. Enable cookies in your browser
2. Reload the PubMed page
3. Navigate to the specific article of interest
FETCH: https://www.sciencedirect.com/science/article/pii/S0004370200000813  ask: Return the abstract verbatim.
FETCH: https://www.semanticscholar.org/paper/An-Economics-Approach-to-Hard-Computational-Huberman-Lukose/e03479ae034c524b756354896987a1f0e215648c  ask: Return the abstract verbatim.
SEARCH: Hellsten BaCO "A Fast and Portable Bayesian Compiler Optimization Framework" ASPLOS 2023 arXiv
  -> The server returned HTTP 403 Forbidden.

The response body was not retrieved. If this URL requires authentication, use an authenticated tool (e.g. `gh` for GitHub, or an MCP-provided fetch tool) instead of WebFetch.
  -> The server returned HTTP 403 Forbidden.

The response body was not retrieved. If this URL requires authentication, use an authenticated tool (e.g. `gh` for GitHub, or an MCP-provided fetch tool) instead of WebFetch.
FETCH: https://arxiv.org/abs/2212.11142  ask: Return the abstract verbatim, including the numeric claims and how known/unknown constraints are handled.
SEARCH: Schoonhoven van Werkhoven Batenburg "Benchmarking optimization algorithms for auto-tuning GPU kernels" IEEE Transactions on Evolutionary Computation
SEARCH: Willemsen van Nieuwpoort van Werkhoven "Bayesian Optimization for auto-tuning GPU kernels" PMBS 2021 arXiv
  -> # BaCO Abstract Summary

The abstract states that BaCO is "a general purpose autotuner for modern compilers targeting CPUs, GPUs, and FPGAs" that provides flexibility to handle various parameter types.

**Parameter handling:** The framework manages "permutation, ordered, and continuous parameter types along with both known and unknown parameter constraints."

**Performance claims:** According to the abstract, BaCO achieves the following results:
- Delivers "on average 1.36x-1.56x faster code with a tiny search budget"
- Reaches "expert-level performance 2.9x-3.9x faster" compared to current state-of-the-art autotuners

The framework employs "Bayesian optimization algorithms specialized towards the autotuning domain" to optimize code across three compiler systems: TACO, RISE & ELEVATE, and HPVM2FPGA.
FETCH: https://arxiv.org/abs/2210.01465  ask: Return the abstract verbatim. In particular: which algorithms performed best, any statement that the best algorithm depends on time budget or search space, and any negative result for Bayesian optimiz
FETCH: https://arxiv.org/html/2111.14991  ask: Return the abstract verbatim and key quantitative results; note how invalid configurations are handled and whether BO beat other strategies on all kernels or only some (e.g., on small/simple search sp
  -> # Abstract Summary

Here is the verbatim abstract:

"Recent years have witnessed phenomenal growth in the application, and capabilities of Graphical Processing Units (GPUs) due to their high parallel computation power at relatively low cost. However, writing a computationally efficient GPU program (kernel) is challenging, and generally only certain specific kernel configurations lead to significant increases in performance. Auto-tuning is the process of automatically optimizing software for highly-efficient execution on a target hardware platform. Auto-tuning is particularly useful for GPU programming, as a single kernel requires re-tuning after code changes, for different input data, and for different architectures. However, the discrete, and non-convex nature of the search space creates a challenging optimization problem. In this work, we investigate which algorithm produces the fastes
  -> # Bayesian Optimization for Auto-Tuning GPU Kernels: Summary

## Abstract
"Finding optimal parameter configurations for tunable GPU kernels is a non-trivial exercise for large search spaces, even when automated." The authors address this through Bayesian Optimization, introducing novel techniques to handle discrete, constrained search spaces with invalid configurations.

## Key Quantitative Results

**Performance gains:**
- Advanced multi (their best method) achieves **49.7% better** performance than the top competitor (Genetic Algorithm) in Kernel Tuner
- Outperforms second-best method by **75%** (Simulated Annealing)
- Dramatically exceeds alternative BO frameworks (BayesianOptimization, Scikit-optimize)

**Test kernels evaluated:**
- GEMM: 17,956 configurations (0% invalid)
- Convolution: 9,400 configurations (38.5% invalid)
- PnPoly: 8,184 configurations (3.9% invalid)

**Budget:** 2
DOWNLOAD: https://arxiv.org/html/2111.14991
DOWNLOAD: https://arxiv.org/pdf/2210.01465
SEARCH: Kuhn Wallace Gallo 2004 "Software fault interactions and implications for software testing" IEEE TSE six-way interactions
SEARCH: Rockafellar Uryasev 2000 "Optimization of conditional value-at-risk" Journal of Risk
SEARCH: Strong Oakley Brennan 2014 "Estimating multiparameter partial expected value of perfect information from a probabilistic sensitivity analysis sample: a nonparametric regression approach"
FETCH: https://pmc.ncbi.nlm.nih.gov/articles/PMC4819801/  ask: Return the abstract verbatim, the definition of partial EVPI, and reported computation-time and accuracy comparisons versus nested two-level Monte Carlo (numbers).
DOWNLOAD: https://csrc.nist.gov/CSRC/media/Projects/automated-combinatorial-testing-for-software/documents/kuhn-wallace-gallo-tse-preprint.pdf
  -> # Academic Article Summary

## Abstract
The paper presents a nonparametric regression-based method for estimating partial Expected Value of Perfect Information (EVPI) using only a probabilistic sensitivity analysis sample, without requiring computationally expensive nested Monte Carlo loops. Two regression approaches are implemented: Generalized Additive Models (GAM) and Gaussian process regression. R code is provided for implementation.

## Partial EVPI Definition
Partial EVPI represents "the expected difference between the value of the optimal decision based on perfect information about those inputs and the value of the decision made only with prior information." Mathematically:

EVPI(Xi) = E_Xi[max_d E_{X-i|Xi}{NB(d,Xi,X-i)}] − max_d E_X{NB(d,X)}

## Computation-Time and Accuracy Comparisons

**Case Study 1 (Simple Decision Tree, 10,000 model runs):**

| Method | Time | Partial EVPI (
SEARCH: Wan Karniadakis 2005 "adaptive multi-element generalized polynomial chaos" discontinuities abstract Journal of Computational Physics
SEARCH: Witteveen Iaccarino "Simplex stochastic collocation with random sampling and extrapolation for nonhypercube probability spaces" discontinuities
SEARCH: Xiu Karniadakis 2002 "The Wiener-Askey polynomial chaos for stochastic differential equations" SIAM Journal on Scientific Computing abstract exponential convergence
DOWNLOAD: https://www.math.lsu.edu/~xlwan/papers/journal/megpc1.pdf
DOWNLOAD: https://arxiv.org/pdf/2107.07511
DOWNLOAD: https://arxiv.org/html/2107.07511$v);
FETCH: https://arxiv.org/abs/2208.02814  ask: Return title, authors, venue if stated, and the abstract verbatim, including the assumption on the loss (bounded, monotone) and the guarantee form (O(1/n) tightness).
SEARCH: GPTune multitask multifidelity autotuning PPoPP 2021 Liu Li Demmel transfer learning results
SEARCH: Kennedy O'Hagan 2000 Biometrika "Predicting the output from a complex computer code when fast approximations are available" autoregressive
  -> # Paper Summary

**Title:** Conformal Risk Control

**Authors:** Anastasios N. Angelopoulos, Stephen Bates, Adam Fisch, Lihua Lei, Tal Schuster

**Venue:** arXiv (Statistics > Methodology)

**Abstract:**

"We extend conformal prediction to control the expected value of any monotone loss function." The method generalizes split conformal prediction with associated coverage guarantees. The procedure achieves tightness characterized as an "O(1/n) factor." Extensions address distribution shift, quantile risk control, multiple and adversarial settings, and U-statistics expectations. Applications span computer vision and natural language processing, demonstrating control of false negative rates, graph distance, and token-level F1-scores.

**Key Technical Details:**
- **Loss assumption:** The algorithm handles monotone loss functions
- **Guarantee form:** The method is tight up to an O(1/n) fact
FETCH: https://www.tonyohagan.co.uk/academic/abs/techrep9.html  ask: Return the abstract verbatim.
DOWNLOAD: https://liuyangzhuan.github.io/docs/GPTuneBand.pdf
  -> # Abstract

"We consider prediction and uncertainty analysis for complex computer codes which can be run at different levels of sophistication. In particular, we wish to improve efficiency by combining expensive runs of the most complex versions of the code with relatively cheap runs from one or more simpler approximations. A Bayesian approach is described in which prior beliefs about the codes are represented in terms of Gaussian processes. An example is presented using two versions of an oil reservoir simulator."
FETCH: https://arxiv.org/abs/1805.08166  ask: Return title, authors, abstract verbatim. Does it mention a rank-based loss for the cost model?
SEARCH: Kaufman "A Learned Performance Model for Tensor Processing Units" MLSys 2021 Kendall tau ranking autotuner
  -> **Title:** Learning to Optimize Tensor Programs

**Authors:** Tianqi Chen, Lianmin Zheng, Eddie Yan, Ziheng Jiang, Thierry Moreau, Luis Ceze, Carlos Guestrin, Arvind Krishnamurthy

**Abstract:** "We introduce a learning-based framework to optimize tensor programs for deep learning workloads. Efficient implementations of tensor operators, such as matrix multiplication and high dimensional convolution, are key enablers of effective deep learning systems. However, existing systems rely on manually optimized libraries such as cuDNN where only a narrow range of server class GPUs are well-supported. The reliance on hardware-specific operator libraries limits the applicability of high-level graph optimizations and incurs significant engineering costs when deploying to new hardware targets. We use learning to remove this engineering burden. We learn domain-specific statistical cost models to gui
DOWNLOAD: https://arxiv.org/pdf/2008.01040
DOWNLOAD: https://proceedings.mlsys.org/paper_files/paper/2021/file/6bcfac823d40046dca25ef6d6d59cc3f-Paper.pdf
FETCH: https://www.risk.net/journal-risk/2161159/optimization-conditional-value-risk  ask: Return the abstract verbatim.
SEARCH: Sortino ratio downside deviation versus Sharpe ratio penalizes upside volatility original paper Sortino Price 1994 "Performance measurement in a downside risk framework"
SEARCH: Mytkowicz Diwan Hauswirth Sweeney 2009 "Producing wrong data without doing anything obviously wrong" ASPLOS measurement bias link order environment size
  -> # Abstract

"A new approach to optimizing or hedging a portfolio of financial instruments to reduce risk is presented and tested on applications. It focuses on minimizing conditional value-at-risk (CVaR) rather than minimizing value-at-risk (VaR), but portfolios with low CVaR necessarily have low VaR as well. CVaR, also called mean excess loss, mean shortfall, or tail VaR, is in any case considered to be a more consistent measure of risk than VaR. Central to the new approach is a technique for portfolio optimization which calculates VaR and optimizes CVaR simultaneously. This technique is suitable for use by investment companies, brokerage firms, mutual funds, and any business that evaluates risk. It can be combined with analytical or scenario-based methods to optimize portfolios with large numbers of instruments, in which case the calculations often come down to linear programming or no
FETCH: https://sape.inf.usi.ch/publications/asplos09  ask: Return the abstract verbatim.
SEARCH: Sinha "Not All GPUs Are Created Equal: Characterizing Variability in Large-Scale, Accelerator-Rich Systems" SC22 variability percent
  -> # Abstract

"This paper presents a surprising result: changing a seemingly innocuous aspect of an experimental setup can result in a systems researcher drawing wrong conclusions from an experiment."

The researchers demonstrate that measurement bias—a phenomenon documented in natural and social sciences—significantly affects computer systems research. Their literature survey of 133 recent papers found that none adequately addressed this issue, despite the bias occurring across multiple architectures, compilers, and benchmark programs.

To address this problem, the authors propose two approaches: causal analysis for detecting measurement bias and setup randomization for preventing it.
FETCH: https://arxiv.org/abs/2208.11035  ask: Return the abstract verbatim, including numbers on performance variation and which GPUs/clusters/workloads (e.g., SGEMM).
SEARCH: Morris 1991 "Factorial sampling plans for preliminary computational experiments" Technometrics elementary effects; Campolongo Cariboni Saltelli 2007 improved screening mu star
  -> # Abstract Summary

The abstract reports significant GPU performance variability across five major computing clusters:

**Key Performance Findings:**
- "8% (max 22%) average performance variation" despite identical GPU architecture and SKU
- Outliers reach "1.5X slower than the median GPU"

**Systems Studied:**
Oak Ridge Summit, Sandia Vortex, TACC Frontera and Longhorn, and Livermore Corona—collectively representing over 90% of GPUs at these facilities.

**Data Collection:**
Over 18,800 hours of measurements across diverse applications stressing different GPU components.

**Root Causes:**
The variation stems from GPU power management and manufacturing differences, even when machines share identical specifications and architecture.

The research emphasizes this variability presents challenges for efficient HPC workload deployment on modern GPU clusters, requiring systems designed to acco
FETCH: https://salib.readthedocs.io/en/latest/api/SALib.sample.html  ask: For the Saltelli/Sobol sampler: how many model evaluations are generated (N*(2D+2) or N*(D+2)), is there support for 'groups' in the problem definition, and what does it say about calc_second_order an
SEARCH: Constantine Dow Wang 2014 "Active subspace methods in theory and practice: applications to kriging surfaces" SIAM SISC abstract
  -> # SALib Sampling Analysis

## Saltelli/Sobol Sampler

**Model Evaluations:**
The documentation states that "If *calc_second_order* is False, the resulting matrix has `N * (D + 2)` rows" and "If *calc_second_order* is *True*, the resulting matrix has `N * (2D + 2)` rows."

**Group Support:**
There is no mention of group support in the Sobol sampler documentation provided. The Shapley sampler explicitly notes that "Grouped parameters are not supported," but this limitation is not stated for Sobol.

**Power-of-2 Recommendation:**
The documentation recommends that "both *skip_values* and *N* be a power of 2" for optimal results, though scrambling is now the preferred approach over skip_values.

## Morris Sampler

The documentation does not indicate whether the Morris sampler supports groups. The Morris sampling documentation focuses on optimization strategies (BruteForce and LocalOptimisatio
FETCH: https://salib.readthedocs.io/en/latest/user_guide/advanced.html  ask: Does SALib support grouping parameters ('groups' key)? Which methods support groups (Sobol, Morris)? Quote the text.
FETCH: https://arxiv.org/abs/1304.2070  ask: Return the abstract verbatim.
  -> # SALib Group Parameter Support

Yes, SALib supports grouping parameters through the `groups` key. 

**Supported Methods:**

According to the documentation, grouping is available for the Sobol and Morris methods specifically. The page states: "Groups can be specified in two ways for the Sobol and Morris methods."

**Key Quote:**

"It is sometimes useful to perform sensitivity analysis on groups of input variables to reduce the number of model runs required, when variables belong to the same component of a model, or there is some reason to believe that they should behave similarly."

This feature allows researchers to analyze related parameters together, which decreases the computational cost by requiring fewer model evaluations.
  -> # Abstract

"Many multivariate functions in engineering models vary primarily along a few directions in the space of input parameters. When these directions correspond to coordinate directions, one may apply global sensitivity measures to determine the most influential parameters. However, these methods perform poorly when the directions of variability are not aligned with the natural coordinates of the input space. We present a method to first detect the directions of the strongest variability using evaluations of the gradient and subsequently exploit these directions to construct a response surface on a low-dimensional subspace---i.e., the active subspace---of the inputs. We develop a theoretical framework with error bounds, and we link the theoretical quantities to the parameters of a kriging response surface on the active subspace. We apply the method to an elliptic PDE model with co
SEARCH: PyTorch inductor origami ROCm GEMM config selection max-autotune hipBLASLt origami heuristic
FETCH: https://github.com/pytorch/pytorch/pull/186644  ask: Summarize what this PR does: how Origami is used in TorchInductor (ranking configs? reducing the set of configs benchmarked in max-autotune? top-k?), its state (merged/open), and any reported numbers 
  -> # PyTorch PR #186644: Origami Enabled for ROCm

## Status
**Merged** (commit f999d14, June 25, 2026)

## What It Does
This pull request enables Origami by default for ROCm GPUs in PyTorch's Inductor compiler. According to the PR description, the change flips the default configuration so that `rocm.origami` now defaults to "on" rather than requiring explicit enablement.

## How Origami Works
Based on the analysis in the PR thread, Origami functions as a grid/workgroup mapping optimization that disables flexible memory layouts when active. The code change tightens its activation: it only engages when running on ROCm hardware **and** when `max_autotune` or `max_autotune_gemm` is enabled. The key mechanism is that `_need_to_fix_layout()` now returns `True` only under these conditions, forcing fixed strides instead of flexible layouts.

## Impact Assessment
Multiple CI analyses confirmed the 
DOWNLOAD: https://raw.githubusercontent.com/pytorch/pytorch/main/torch/_inductor/config.py
DOWNLOAD: https://raw.githubusercontent.com/pytorch/pytorch/main/torch/_inductor/template_heuristics/triton.py
DOWNLOAD: https://raw.githubusercontent.com/pytorch/pytorch/main/$p);
NOTE: Prompt is too long

## Downloaded files still on disk (grep these instead of re-downloading)
/tmp/pdfx/ckg.txt
/tmp/pdfx/conf.html
/tmp/pdfx/conf.txt
/tmp/pdfx/gptb.txt
/tmp/pdfx/inductor_config.py
/tmp/pdfx/kuhn.txt
/tmp/pdfx/megpc.txt
/tmp/pdfx/ogilvie.txt
/tmp/pdfx/saltelli.txt
/tmp/pdfx/schoon.txt
/tmp/pdfx/song.txt
/tmp/pdfx/t.py
/tmp/pdfx/tpu.txt
/tmp/pdfx/tpu2.txt
/tmp/pdfx/tri.py
/tmp/pdfx/willemsen.html
/tmp/pdfx/willemsen.txt
/tmp/pdfx/x.py