# Origami design reading guide

Start here for the edited reports. Open the [HTML reading guide](index.html) for
browser navigation, or follow the Markdown links below in the repository.

These documents describe the October 1–3, 2026 analysis and design experiments.
They are ready to read, not an approved architecture or a claim about the latest
implementation. Each report records its source version and evidence limits.

## Recommended reading order

| Read | What you will learn | Formats |
| --- | --- | --- |
| 1. Library overview and findings | What Origami does today, a worked example, correctness risks, build evidence and compiler-derived type relationships | [Markdown](design-analysis-2026-10-01.md) · [HTML](design-analysis-2026-10-01.html) |
| 2. Design boundaries and customization | The mental model, architectural anti-patterns, ownership, C++ patterns and whether `tag_invoke` fits | [Markdown](design-followup-2026-10-02.md) · [HTML](design-followup-2026-10-02.html) |
| 3. Before-and-after examples | 45 concrete examples of the proposed changes and their limits | [Markdown](design-examples-2026-10-02.md) · [HTML](design-examples-2026-10-02.html) |
| 4. Connected design walkthroughs | Five worked designs with diagrams, current-code excerpts and runnable alternatives | [Markdown](design-walkthroughs-2026-10-03.md) · [HTML](design-walkthroughs-2026-10-03.html) |
| 5. Future-design research | 42 reviewed idea cards, competing approaches, developer questions and unresolved research gaps | [Markdown](origami-research-2026-10-03.md) · [HTML](origami-research-2026-10-03.html) |
| 6. Churn and additive extension | Which files change together and what a one-file extension can—and cannot—promise | [Markdown](churn-analysis-2026-10-02.md) · [HTML](churn-analysis-2026-10-02.html) |

## Individual walkthroughs

- **Workload ownership:** [Markdown](design-walkthrough-attention-2026-10-03.md) · [HTML](design-walkthrough-attention-2026-10-03.html)
- **Prediction outcomes:** [Markdown](design-walkthrough-outcomes-2026-10-03.md) · [HTML](design-walkthrough-outcomes-2026-10-03.html)
- **Plan identity:** [Markdown](design-walkthrough-plans-2026-10-03.md) · [HTML](design-walkthrough-plans-2026-10-03.html)
- **Staged evaluation:** [Markdown](design-walkthrough-staging-2026-10-03.md) · [HTML](design-walkthrough-staging-2026-10-03.html)
- **Compile-time and runtime input binding:** [Markdown](design-walkthrough-binding-2026-10-03.md) · [HTML](design-walkthrough-binding-2026-10-03.html)

## Research archive

The [archive index](archive/README.md) contains prompts, review
history, original research outputs, raw measurements, editable diagrams, example
source, and reproduction tools. You do not need to read it before the reports.
Reports link directly to relevant evidence when needed.

Private meeting notes and transcripts are excluded from version control. They
inform design questions, but are not included in the reports or archive. Original
analysis evidence and benchmark inputs remain unchanged. Some archived research contains known
errors and is explicitly labeled historical.

Report filenames stay at their original locations so existing reading links remain
valid. HTML files can be opened locally; GitHub's file browser does not publish
them as a website. Nothing in this organization change reruns GPU measurements
or approves the proposed designs.
