# Input-binding walkthrough: validation — 2026-10-03

This fifth walkthrough compares compile-time binding with runtime preparation and
cached results. It adds documentation, executable examples and a synthetic host
benchmark; no production Origami code was changed.

## Completed checks

- `walkthrough-binding/benchmark_binding.py` compiled ten batch variants separately
  using GCC 13.3.0, C++17, `-O3 -ffp-contract=off` and warnings as errors, without
  link-time optimization. Three shuffled compilation runs per object record wall
  times; `size` records object text-category bytes.
- The benchmark ran on an AMD EPYC 7513 with CPU affinity set to CPU 0. Each timing
  includes 8,192 batches of 256 evaluations. Nine randomized rounds across fifteen
  eligible scenario/variant pairs produced 135 raw CSV rows. Batch checksums match
  the runtime reference before timing. Saved JSON includes commands, environment,
  dimensions, source hashes, raw-data hash and summaries.
- `verify_design_series.py` compiled and ran all four additional examples at `-O2`
  with warnings as errors. The binding example checks all eight guarded variants
  over 1,296 requests, prepared-value consistency, changed-input fallback and
  rejection of negative/non-finite instruction latency. Its output matches the
  narrative. `verify_walkthrough.py` passed the original attention tests separately.
- SVG/Excalidraw checks passed for labels, element IDs, arrow/text bindings, text
  bounds and accessible descriptions.
- `verify_report.py` passed: 1,535 original fields, 181 original source links,
  42 reviewed card bodies, 1,477 local links, unique IDs and 35 source-exact C++
  listings in each standalone/embedded set. Five walkthroughs and the reading
  guide retain their prose in generated HTML under the checker's normalization.
- The binding table renderer verifies code/raw-data hashes and recomputes each
  median/minimum/maximum from saved CSV. Rendering does not run a fresh benchmark.
- `render_report.py --check` reproduces generated Markdown and HTML. The October 2
  follow-up was also rebuilt with its documented Pandoc options.
- Local Chromium checks at 1280- and 390-pixel widths found no page-level horizontal
  overflow on the new walkthrough, research report, reading guide or follow-up.
  The main report contains five inline SVGs. No new diagram label exceeds its node.
  The diagram and mobile prose were visually inspected; HTTP/HTTPS were blocked.

## Interpretation and limits

On changing-problem inputs, the saved medians are approximately 1.730 ns for the
generic phase, 1.174 ns for compiled hardware/configuration binding and 1.170 ns
for runtime preparation. On fixed inputs, the fully static and runtime-cached
paths both round to 0.688 ns. These are phase/batch measurements, not complete
library speedups; the narrative reports all measured variants, including those
without a clear benefit.

Setup, validation, compatibility checks and dispatch selection are excluded.
Clock frequency and other activity on the shared host are not controlled. The
fixture reduces both arithmetic and input loads when using preparation; a generic
batch API with shared runtime inputs remains an unmeasured alternative. Compilation
and object sizes are small-fixture observations, not full-library build results.
No GPU was used, and no production model or saved WGM sweep was rerun. The original
research/evidence manifest remains unchanged and passes its checks.

Browser inspection used local files, not the artifact viewer's routing. The C++
tests establish bounded consistency, not full-model parity, exhaustive numerical
coverage, production-safe ownership or a recommendation to ship every variant.
