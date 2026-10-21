---
title: "Origami design follow-up: committee review"
date: "2026-10-02"
lang: en
---

Three independent subagents reviewed the [design follow-up](../design-followup-2026-10-02.html)
after the initial draft was complete. They reported three medium-severity contract
gaps and six low-severity wording or reference issues. All nine were corrected,
and each reviewer checked and closed their findings. No high-severity finding or
remaining material concern was reported within their review scopes.

This is an agent review of a design proposal and interface experiment. It is not
maintainer approval or evidence that the proposed runtime implementation works.

Subsequent example work: the [45-case catalog](../design-examples-2026-10-02.html)
added a runnable probe that observed `data_type_to_bytes(None) == -0.125`.
The original report and follow-up now describe the risk of invalid output-cost
arithmetic, correcting the earlier inference about omitted output traffic. This
new evidence postdates the committee review and is not covered by its closure.

## Committee and scope

| Reviewer | Independent assignment | Final assessment |
| --- | --- | --- |
| `source_review` | Check source claims, source references, calibration units, CMake scope and candidate-set dependencies against repository code | All three findings closed in Markdown. Reviewer also requested HTML regeneration; the primary agent regenerated it afterward. |
| `api_review` | Check architecture, `tag_invoke` trade-offs, C++17 interface, ownership, errors and calibration contracts | All three findings closed; example still compiles under strict C++17 checking. No remaining material concern within the sketch's declared scope. |
| `reader_review` | Check library analogy, unexplained concepts, evidence wording and whether the documents answer the requested design questions | All three findings closed. Documentation and interface experiment ready within the stated scope. |

## Findings and resolutions

| ID | Severity | Finding | Resolution |
| --- | --- | --- | --- |
| S1 | Medium | The proposed complete prediction-cache key omitted candidate-set context, although cache-hint availability can change rejection | A4 now requires candidate-set-derived context, or explicitly limits caching to set-independent raw latency. |
| S2 | Low | Launch-dispatch function was called `select_grid` | Corrected to `streamk::select_grid_size`. |
| S3 | Low | Architecture-constant lookup was attributed to `hardware.cpp` | Corrected to `hardware_t::get_arch_constants` in `hardware.hpp`, with discovery in `hardware.cpp`. |
| A1 | Medium | Near-best ranking lacked range, zero-score, threshold and tie semantics | Defined finite [0,1] options, an anchored group relative to the minimum, inclusive threshold, zero handling, plan tie order, candidate prefix order and exact-cost suffix order. Marked this experiment's policy as different from legacy ranking. |
| A2 | Medium | Revision labels and callback lifetime did not ensure deterministic prediction | Required immutable model/calibration state and observers that do not change prediction inputs. Stated that type erasure cannot enforce this rule. |
| A3 | Low | Equal-priority disjoint calibration patches lacked a defined order for recorded rule IDs | Specified `(priority, rule_id)` ordering with bytewise UTF-8 ID comparison. Conflicting same-priority fields remain errors. |
| R1 | Low | `std::algorithms` looked like an actual standard C++ facility | Replaced with standard algorithms and the real names `std::sort` and `std::min_element`. |
| R2 | Low | GEMM, CU, workgroups and splitting needed an introduction | Added short definitions before they are used in the example and analysis. |
| R3 | Low | Two passages in the original Markdown still called `BUILD_SHARED_LIBS` global | Replaced them with directory-scoped wording and an explicit target-kind recommendation. |

The source reviewer also checked coefficient units. The schema now explains that
tile weight is dimensionless and tail overhead is cycles per tail sub-iteration.

## Verification and limits

The primary agent compiled the updated caller with:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsyntax-only shared/origami/docs/archive/origami-api-sketch.cpp
```

The check passed. The API reviewer independently compiled the caller and repeated
the check after corrections. These checks establish syntax and type consistency;
the declared API has no linked implementation.

Python's JSON Schema validator accepted the schema and illustrative profile.
Six boundary checks passed: explicit zero accepted; negative weight, empty patch,
unknown coefficient, unknown schema revision, and production evidence in this
illustrative-only format rejected. Semantic conflict detection and model-domain
validation need a future loader and were not tested as implemented behavior.

The primary agent regenerated the HTML after review. Its styling and diagram are
embedded, so reading the report requires no network assets. Source links require
the repository checkout. Automated checks verified all 49 links across the follow-up
and review pages, including local HTML anchors, and found no external asset loads.
The report's title, contents and introductory layout were also inspected in a
headless-browser screenshot at 1400 × 1100. This was not a full mobile or print
layout review. The initial SWC build and compiler/static-analysis
results remain those recorded in the original report; the committee did not rerun
them. No GPU performance measurements or consumer integration tests were performed
for this documentation update.

## Regenerate the reports

The Markdown files are the editable sources. From the repository root:

```sh
pandoc shared/origami/docs/design-followup-2026-10-02.md --standalone --toc --toc-depth=2 --include-in-header=shared/origami/docs/archive/design-followup-style.html -o shared/origami/docs/design-followup-2026-10-02.html
pandoc shared/origami/docs/archive/design-review-2026-10-02.md --standalone --include-in-header=shared/origami/docs/archive/design-followup-style.html -o shared/origami/docs/archive/design-review-2026-10-02.html
```

The [C++ header](origami-api-sketch.hpp), [caller](origami-api-sketch.cpp),
[calibration schema](origami-calibration.schema.json), and
[example profile](origami-calibration.example.json) are companion design artifacts.
They are not installed headers, build targets, or production configuration.
