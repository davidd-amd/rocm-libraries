# Correction-pass validation — 2026-10-03

The corrected main report, historical audit, and complete reviewed synthesis input
were generated locally with Python 3 and Pandoc 3.1.3. These are documentation
checks, not a rerun of the research agents or GPU performance experiments.

## Completed checks

- Python syntax compilation of `render_report.py` and `verify_report.py` passed.
- `verify_report.py --check-baselines` passed: all 1,535 original nonempty text
  fields appear in the historical audit after normalization, and all 181 original
  web-source URLs are links.
- All 42 corrected card bodies appear in their own HTML sections. Corrected
  evidence and synthesis text, summary counts, preserved-input hashes, saved
  sweep totals, and 322 local links passed. Both HTML files have unique IDs.
- Baseline inspection covered 18,400 rows across seven architectures. Every
  top-three list repeats the same non-WGM configuration with WGM 1, 4, and 8.
  The maximum number of distinct macrotiles in a saved top-five row is two.
- `render_report.py --check` passed: regenerated Markdown matches the saved
  Markdown, and regenerated HTML is byte-identical with the same Pandoc version.
- The six evidence files copied from the temporary directories match their
  originals byte-for-byte: the measurement script, build log, three output logs,
  and original rendering checker.

Six additional in-memory corruption probes passed. The checks rejected a missing
reviewed card passage, missing original audit text, broken local fragment link,
duplicate card ID, changed preserved input, and stale generated HTML. These probes
used mocked file reads; they did not alter the saved artifacts.

## Not established by these checks

Text normalization is not literal character equality. A linked citation is not
a verified external source. Local links were checked against files and HTML IDs,
not through the artifact-viewer web application's routing. Saved model-evaluation
logs are not fresh device measurements. No proposed architecture's performance,
compile-time benefit, or prediction quality was validated by this pass.
