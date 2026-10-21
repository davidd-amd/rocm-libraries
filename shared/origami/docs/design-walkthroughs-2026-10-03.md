---
title: "Origami design walkthroughs: a connected reading guide"
date: "2026-10-03"
lang: en
---

The first attention example asked whether different workloads could share ranking
without sharing a GEMM-shaped configuration. Four more examples now follow the
consequences of that choice: how an evaluator reports its result, which settings
the result describes, which work can be reused or explained, and whether compiling
known inputs offers anything beyond ordinary runtime preparation.

Each discussion follows the [accepted minimum standard](archive/visual-code-walkthrough-standard.md):
a developer need, a current-code diagram and source excerpts, an alternative with
runnable C++17 code, demonstrated behavior, and migration limits. They are design
experiments, not production patches or a selected architecture.

## Read these as one design discussion

| Order | Question | Current constraint | What the example demonstrates |
| --- | --- | --- | --- |
| 1. [Workload ownership](design-walkthrough-attention-2026-10-03.html) | Who defines the candidate, evaluator, and selection preference? | The shared interface and ranking policy read GEMM-shaped fields. | Attention and an unrelated reduction configuration reuse one ranker without a central model enum. |
| 2. [Prediction outcomes](design-walkthrough-outcomes-2026-10-03.html) | What does an estimate or rejection mean? | Capacity failures and selection preferences can become the same numeric sentinel. | Policy changes preserve costs and keep unavailable outcomes distinct. |
| 3. [Plan identity](design-walkthrough-plans-2026-10-03.html) | Which settings did the model actually evaluate? | GEMM estimation predicts mapping internally, while simulation consumes the supplied mapping. | Fixed requests retain their settings; automatic preparation records a choice that evaluation does not remake. |
| 4. [Staged evaluation](design-walkthrough-staging-2026-10-03.html) | What is known early, and how can one formula serve several uses? | Concrete phase arithmetic is evaluated inside the per-call model; a separate explanation risks duplicating it. | A prepared phase serves changing inputs, and numeric/explanation interpreters agree on a bounded 432-case grid. |
| 5. [Input binding](design-walkthrough-binding-2026-10-03.html) | Which inputs belong at C++ compile time, runtime setup, or per call? | Real dependencies cross hardware/configuration/problem records; per-call caching alone does not express reuse across calls. | Eight compile/runtime combinations, guarded fallback and runtime baselines; a bounded host benchmark finds preparation matches H/C specialization on changing problems. |

Follow this order for the design argument. The research report embeds the same
discussions beside the relevant idea cards, whose family order is different.

## How the proposals fit—and where they do not yet fit

One possible separation is: the workload owner describes candidates; a planner
resolves choices that are actually known; an evaluator returns evidence about the
resolved candidate; a policy selects from that evidence. Preparation and alternative
formula interpretations belong inside evaluation where their dependencies permit.

These responsibilities can be evaluated separately. A typed result does not require
an expression language. Explicit planning does not require a new ranking algorithm.
Preparing runtime values does not require templates, and choosing templates does
not establish a faster binary.

The examples are deliberately **independent executable slices**, not one assembled
library. In particular, the attention example returns an optional relative cost;
the outcomes example refines that into a reasoned cycle estimate. They would need
one agreed result interface before composition. The plan example represents only
three mapping choices, and the staging example models only a steady-state phase.
Their types must not be combined as if they already describe a complete launch or
end-to-end cost.

| Responsibility to agree on | Requirement before combining the examples |
| --- | --- |
| Candidate and execution identity | Preserve all backend-relevant fields; distinguish execution equality from cache reuse and ranking equivalence. |
| Result meaning | Agree on units, validity, unsupported cases, policy exclusion, and legacy fallback behavior. |
| Preparation | Identify exactly which inputs are fixed, who owns their lifetime, and when model/profile changes invalidate reuse. |
| Selection | Preserve existing ordering for legacy consumers, or explicitly expose a different policy. |
| Extension ownership | Keep new behavior independently implementable without implying every model supports every workload. |

In Iglberger's modern framing, these choices start with responsibilities and
dependencies. Strategy describes replaceable behavior, not a mandatory class
hierarchy. A plan or result is not a Command merely because it is stored for later
use. A closed result vocabulary can coexist with open evaluator types.

## Evidence versus opportunity

The examples exercise API behavior using invented costs and a bounded arithmetic
reference. They do not measure GPU performance, prove full-model parity, or validate
a more accurate predictor. The input-binding example additionally measures a
synthetic host phase, not the full selector. Its runtime preparation and cached-result
baselines keep caching benefits separate from template benefits.
The saved WGM sweep remains historical CPU model evidence;
it was not rerun for these discussions.

Each page names an incremental adoption test. The common constraint is to leave
existing callers intact until a compatibility adapter preserves their complete
behavior, including rejection handling and near-best ordering. Architectural
clarity is useful, but it is not evidence that a rewrite pays for itself.

## Design still open for further walkthroughs

| Area | Question not settled by these examples |
| --- | --- |
| Calibration and experiment state | How are profiles, runtime options, and model versions supplied reproducibly without hidden process state? |
| Backend adapters | Which conversions preserve the settings of an executable kernel, and who owns compatibility? |
| Graph and fusion costs | Which costs compose across kernels, and how are memory traffic, concurrency, and launch overhead represented? |
| Uncertainty and model detail | How is uncertainty calibrated, and when does a more expensive model improve the actual selection? |
| Distribution and bindings | Which types remain open at source level, and what additional ownership/version rules do Python or binary plugins require? |

Those are useful next discussions, not an implementation roadmap. Competing
designs can meet the same explanatory standard without being forced into the
interfaces shown here.

## Reproduce and inspect

From the repository root:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_walkthrough.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_report.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

The C++ checks require a C++17 compiler, not ROCm or GPU access. Rendering requires
Pandoc. Current-code excerpts are pinned to `413bdefb94ab43c65c944a345c7fdae123f53827`;
proposed listings come from the actual compiled examples. Editable diagrams and
source narratives live in `archive/research-2026-10-03/walkthrough-*`.

[Return to the research report](origami-research-2026-10-03.html) or
[the original design follow-up](design-followup-2026-10-02.html).
