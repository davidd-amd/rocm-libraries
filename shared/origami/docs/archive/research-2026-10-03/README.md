# Corrected Origami research report

Start with the [corrected report](../../origami-research-2026-10-03.html).
It retains all 42 ideas, but replaces their reading text and the cross-family
synthesis rather than appending corrections to claims known to be wrong.
This remains a divergent study, not a technology ranking or an approved design.

For the expanded architectural discussion, start with the
[connected reading guide](../../design-walkthroughs-2026-10-03.html). Four walkthroughs
cover workload ownership, prediction outcomes, plan identity, and staged evaluation.
The three new examples are embedded at F1-costmodels-1, F3-criticalpath-5, and
F2-staging-1 respectively; the attention example remains at F5-cpp-1. Each has a
standalone HTML page, pinned current-code excerpts, runnable C++17 code, and an
editable diagram. The guide explicitly identifies interfaces that are not yet
compatible across these independent examples.

The [attention visual/code pilot](../../design-walkthrough-attention-2026-10-03.html)
is also embedded under F5-cpp-1. It pairs a diagram and pinned current-code excerpts
with a runnable C++17 alternative. Its structure is the accepted minimum for
subsequent walkthroughs, with stronger problem–solution prose required throughout;
it is not a production refactor or a validated performance improvement. Follow
[the visual/code walkthrough standard](../visual-code-walkthrough-standard.md)
when developing the next example.

## Files and editing

- `reviewed-cards.md`: editable reading versions, with proposal, evidence,
  conditions and limits, experiment, and sources for each stable card ID.
- `reviewed-synthesis.md`: editable evidence summaries, eight combinations,
  seven tensions, 16 developer questions, and 15 study gaps.
- `render_report.py`: builds the main Markdown/HTML, `research-audit.md/.html`,
  all five standalone walkthroughs, the reading guide, and
  `reviewed-synthesis-input.md` from the complete corrected cards.
- `walkthrough-attention/walkthrough.md`: editable pilot narrative.
  `render_walkthrough.py` inserts pinned source excerpts, runnable C++ snippets,
  and the inline SVG. Edit the C++ files rather than their generated listings.
- `walkthrough-outcomes/`, `walkthrough-plans/`, `walkthrough-staging/`, and `walkthrough-binding/`:
  additional narratives, C++ examples/assertions, and editable/inline diagrams.
  `render_design_series.py` assembles them; `design-reading-guide.md` is the
  editable guide. Displayed code is extracted, not maintained separately.
- `walkthrough-binding/benchmark_binding.py`: explicitly reruns the synthetic
  host-phase comparison and replaces its saved CSV/JSON measurements. Rendering
  checks source/raw hashes and recomputes summaries without rerunning the benchmark.
  Runtime setup/guards and full Origami selection are not measured.
- `research-audit.html`: the **historical uncorrected** card and synthesis text,
  including all original source-check notes. Each current card links to its
  original. Known errors in the archive are retained deliberately.
- `divergent-v2-results.json` and `deep-research-results.json`: unchanged original
  results. `review-manifest.json` records their SHA-256 hashes and those of the
  archived evidence. Regeneration fails if a preserved input changes.
- `verify_report.py`: checks text preservation, card anchors, local links,
  summary counts, and the saved sweep totals. It exits nonzero on failure.

Edit the two reviewed Markdown sources, then regenerate. Do not edit generated
files directly. The original `origami-divergent-ideas-v2.js` and
`deep-research-evidence.md` are historical inputs, not the corrected workflow:
that JavaScript's synthesis digest truncates mechanisms and omits corrections.
Do not reuse it unchanged for a new research run. The current synthesis was
edited using the corrected cards; the generated full input records those cards
without claiming that a new agent synthesis run occurred.

## Corrections and evidence scope

The main report distinguishes GEMM estimation from Formocast simulation,
scheduling lower bounds from attainable periods, and relative composable costs
from calibrated time. It corrects the XADD maximization claim and qualifies the
remaining literature transfers. C++ design discussion uses Iglberger's pattern
intent, not an inheritance-versus-templates classification.

The original source-check labels are 7 `ok` and 35 `corrected`, not a fresh
approval of these edited cards. There were 25 distinct evidence claims with
three votes each: 75 votes, 26 refutations, eight majority-refuted claims, and
ten with at least one refutation. Source-entry counts are 158 marked read and
50 recalled; they are not counts of unique full-text verifications.

This pass used saved source checks and local code evidence. It did not repeat
every external-source check, run a new GPU experiment, or validate the proposed
architectures. Earlier evaluator-pilot results remain anecdotal. Original
arguments, rejected numerical details, and further leads are available in the
audit without being presented as current recommendations.

## Rebuild and validate

Run from the repository root with Python 3 and Pandoc (this pass uses 3.1.3):

```sh
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_report.py
python3 shared/origami/docs/archive/research-2026-10-03/render_report.py --check
```

Check the pilot's editable diagram and compile/run its C++17 examples with:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_walkthrough.py
python3 shared/origami/docs/archive/research-2026-10-03/verify_design_series.py
```

This requires `g++` (or `--compiler` with another compatible compiler), not ROCm.
It compares the fixture's actual output with the documented output. The report
checker also verifies all 35 displayed C++ excerpts against their source text
in both the standalone pages and the main research page. The expanded pass is
recorded in [design-series-validation.md](design-series-validation.md).
The fifth walkthrough's benchmark and expanded checks are recorded separately in
[binding-validation.md](binding-validation.md).

The October 2 follow-up links to the pilot from its open/closed-types section.
Its separate rebuild command preserves that document's original rendering options:

```sh
pandoc shared/origami/docs/design-followup-2026-10-02.md -s --toc --toc-depth=2 \
  -H shared/origami/docs/archive/design-followup-style.html \
  -o shared/origami/docs/design-followup-2026-10-02.html
```

The checker verifies the 1,535 original nonempty text fields in the historical
audit and its 181 original web-source links. It also checks each reviewed card's
rendered body in that card's own section, the corrected synthesis, local link
targets, counts, and saved evidence. Text checks normalize whitespace and some
typographical punctuation; they do not establish literal character identity,
correctness of a source, or external URL availability. `--check` regenerates in
a temporary directory and compares generated files without changing them.
Pandoc version differences can require deliberate regeneration.
The completed correction-pass checks are recorded in [validation.md](validation.md).

To recheck the report's statements about the repository's saved rankings:

```sh
python3 shared/origami/docs/archive/research-2026-10-03/verify_report.py --check-baselines
```

That option needs PyYAML and reads the seven architecture baseline files. It
does not run Origami or execute GPU kernels. The original rendering checker is
archived unchanged at `evidence/verify_render_original.py`; it uses old absolute
paths and is not the current validation command.

## Saved workgroup-mapping experiment

`evidence/wgm/` contains the original `measure-original.py`, `build.log`, and
`outA.txt`, `outB.txt`, and `outC.txt`, copied byte-for-byte from the original
temporary work directory. Hashes protect these copies from accidental edits.
The script prints the imported Origami version and path. It evaluates the
analytical model on the CPU using gfx942/gfx950 hardware descriptions and f16;
it does not measure device latency or exercise Formocast simulation.

- A: 24 fixed-candidate cases, each with seven WGM values, checking ranked and
  direct estimation results for bit identity.
- B: candidate-order experiments, including reversing WGM-only ties.
- C: 1,600 rank calls covering 5,250,200 candidate groups. Both architectures
  report zero differing groups and zero mismatches against their saved top-five
  results over 800 requests each.

The source version was `413bdefb94ab43c65c944a345c7fdae123f53827`. The original
container was identified as `origami-py-bld:local`; no immutable image digest or
complete environment capture was preserved. The build log records a CPython
3.10 Linux wheel and its hash, not an archived wheel or complete compiler log.
These limitations prevent claiming an exactly reproducible original environment.

The following is a reconstruction recipe, not the recovered original shell
command. Use a checkout of that source version and an isolated environment with
ROCm/HIP, CMake, a compatible C++ compiler, and the Python build prerequisites
listed in `shared/origami/python/pyproject.toml`. Do not change the current
checkout solely to run this recipe.

```sh
python3 -m pip install './shared/origami/python[test]'
PYTHONPATH="$PWD/shared/origami/python/tests${PYTHONPATH:+:$PYTHONPATH}" \
  python3 shared/origami/docs/archive/research-2026-10-03/evidence/wgm/measure-original.py ABC \
  > /tmp/origami-wgm-rerun.txt
```

The archived script prepends `/src/python/tests`, its original container path.
Use an environment without a conflicting directory there, or mount the intended
checkout's tests there. Verify the printed package path before treating a rerun
as evidence. Keep rerun output separate from the preserved logs. No new model
sweep was run during this correction pass.
