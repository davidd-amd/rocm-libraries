# Origami familiarization and design research

Collected on October 21, 2026. This directory preserves the October 1–3 analysis,
research, design experiments, diagrams, executable examples and supporting evidence.
The proposals are alternatives to evaluate, not an approved architecture or changes
to Origami's production implementation.

## Start here

- [Connected design walkthroughs](design-walkthroughs-2026-10-03.md)
  ([HTML](design-walkthroughs-2026-10-03.html)): workload ownership, prediction
  outcomes, plan identity, staged evaluation and compile-time/runtime input binding.
- [Reviewed research report](origami-research-2026-10-03.md)
  ([HTML](origami-research-2026-10-03.html)): 42 idea cards, corrected synthesis,
  cross-family combinations, tensions, developer questions and research gaps.
- [Design follow-up](design-followup-2026-10-02.md)
  ([HTML](design-followup-2026-10-02.html)): library responsibilities, selection,
  modern C++ pattern intent, extension ownership and specialization.

The Markdown links support repository browsing. Open HTML files locally, or through
a local artifact viewer, for the styled reports and inline diagrams. GitHub's file
browser does not serve these HTML files as a published website.

## Earlier analysis and examples

| Output | Contents |
| --- | --- |
| [Design analysis](design-analysis-2026-10-01.md) / [HTML](design-analysis-2026-10-01.html) | Existing code structure and design observations |
| [Design examples](design-examples-2026-10-02.md) / [HTML](design-examples-2026-10-02.html) | Concrete examples and alternative designs |
| [Design review](design-review-2026-10-02.md) / [HTML](design-review-2026-10-02.html) | Review of the design discussion |
| [Churn analysis](churn-analysis-2026-10-02.md) / [HTML](churn-analysis-2026-10-02.html) | Change-history analysis with retained data and SVGs in `churn/` |
| [Compiler-derived diagrams](clang-uml/2026-10-03/README.md) | PlantUML, focused diagrams, collection receipts and verification |
| [API sketch](origami-api-sketch.hpp) and [implementation](origami-api-sketch.cpp) | Proposed C++ interface, not a production API |
| [Calibration schema](origami-calibration.schema.json) and [example](origami-calibration.example.json) | Proposed calibration data format |
| [Target architecture](origami-target-architecture.excalidraw) | Editable proposed architecture diagram |

The `examples/` directory retains the current/proposed behavior examples. Each
`research-2026-10-03/walkthrough-*` directory contains its narrative, runnable C++
and editable Excalidraw/SVG diagrams. The input-binding directory also retains
benchmark sources, raw measurements, environment details and source hashes.

## Research inputs and preserved history

- [Research prompt](deep-research-prompt.md) and [brief](deep-research-brief-2026-10-03.md)
  describe the divergent investigation and its evidence categories.
- [Walkthrough standard](visual-code-walkthrough-standard.md) records the accepted
  minimum: need, current code, diagram, limitation, alternative, demonstrated
  capability and migration limits.
- [Documentation planning prompt](WAYFINDER_DOCS_PROMPT.md) is a copy of the
  existing `shared/origami/WAYFINDER_DOCS_PROMPT.md`; its original remains in place.
- [Research tooling and evidence guide](research-2026-10-03/README.md) describes
  the corrected sources, renderers, validation and historical measurement records.
- [Historical audit](research-2026-10-03/research-audit.md)
  ([HTML](research-2026-10-03/research-audit.html)) preserves uncorrected research
  and source-check notes. Read the reviewed report for current conclusions.

Original JSON results, salvage notes and evidence logs remain intact. Python cache
files are excluded from version control. Agent session state and unrelated project
outputs are not part of this collection. The external meeting transcript is not
copied here; the documents retain their existing references and meeting-derived
discussion. Some historical receipts contain absolute paths from the original runs.

## Reproduce checks

From the repository root:

```sh
python3 shared/origami/docs/research-2026-10-03/verify_report.py
python3 shared/origami/docs/research-2026-10-03/render_report.py --check
python3 shared/origami/docs/research-2026-10-03/verify_walkthrough.py
python3 shared/origami/docs/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/churn/verify.py
python3 shared/origami/docs/clang-uml/2026-10-03/verify.py
```

The research checks need Python, Pandoc and a C++17 compiler; historical-source
checks also need the cited Git commits. These commands verify existing artifacts
and run host-only examples, not GPU benchmarks. Rebuilding a report or deliberately
replacing benchmark results is documented in the research tooling guide.

The bundle includes an internal-tooling patch under `clang-uml/2026-10-03/` and
meeting-derived material. Confirm that those materials may be published before
pushing this collection to a public repository.
