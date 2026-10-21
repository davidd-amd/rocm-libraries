# Origami research archive

For finished reading material, use the [reading guide](../README.md)
([HTML](../index.html)). This directory preserves the inputs, history, editable
sources and tools behind those reports; it is not a second recommended reading list.

## Background and review history

| Material | Purpose |
| --- | --- |
| [Research prompt](deep-research-prompt.md) and [project brief](deep-research-brief-2026-10-03.md) | Inputs and evidence categories for the divergent investigation |
| [Design committee review](design-review-2026-10-02.md) / [HTML](design-review-2026-10-02.html) | Historical review of the earlier proposal; not approval of later additions |
| [Historical research audit](research-2026-10-03/research-audit.md) / [HTML](research-2026-10-03/research-audit.html) | Original research and source checks, including known errors; use the reviewed report for edited conclusions |
| [Walkthrough standard](visual-code-walkthrough-standard.md) and [documentation prompt](WAYFINDER_DOCS_PROMPT.md) | Authoring requirements and planning history |

Private meeting notes and transcripts are supplied separately and excluded from
version control. They inform design decisions and questions, but are not archived
here and do not establish verified implementation behavior.

## Evidence, examples and editable sources

- [Research tooling guide](research-2026-10-03/README.md): original JSON results,
  corrected card/synthesis sources, renderers, source-check history and validation.
- `research-2026-10-03/walkthrough-*`: editable walkthrough text, runnable C++17
  examples and Excalidraw/SVG diagrams. The input-binding example includes saved
  benchmark measurements and source hashes.
- [Churn evidence](churn/evidence.json): file/commit CSVs, SVG figures and history
  verification scripts in `churn/`.
- [Clang-UML evidence](clang-uml/2026-10-03/README.md): full PlantUML, focused
  diagram, receipts, the tooling patch and integrity checks.
- [API sketch](origami-api-sketch.hpp) and [compile-only example](origami-api-sketch.cpp),
  [calibration schema](origami-calibration.schema.json) and
  [sample profile](origami-calibration.example.json): proposals, not production APIs.
- [Current behavior example](examples/current-behavior.cpp) and
  [proposed behavior example](examples/proposed-behavior.py).
- [Target architecture](origami-target-architecture.excalidraw): editable proposed
  diagram. The HTML fragments here support report rendering; they are not reports.

Raw analysis results, benchmark inputs and hash-protected evidence remain
unchanged. Historical receipts retain their original absolute paths. Python caches
and agent session state are not part of the archive. Confirm publication permission
for the internal-tooling patch before pushing to a public repo.

## Reproduce checks

Run from the repository root:

```sh
python3 shared/origami/docs/archive/verify_layout.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_report.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
python3 shared/origami/docs/archive/research-2026-10-03/verify_walkthrough.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
python3 shared/origami/docs/archive/churn/verify.py
python3 shared/origami/docs/archive/clang-uml/2026-10-03/verify.py
```

The research checks need Python, Pandoc and a C++17 compiler; historical-source
checks also need the cited Git commits. They verify saved evidence and host-only
examples, not GPU performance. The research tooling guide explains regeneration;
renderers write finished reports back to the docs root and retain the audit here.
To rebuild the browser reading guide:

```sh
pandoc shared/origami/docs/README.md --standalone --metadata pagetitle="Origami design reading guide" \
  --include-in-header=shared/origami/docs/archive/design-followup-style.html \
  -o shared/origami/docs/index.html
```
