---
title: "Origami churn: where changes spread and how to contain them"
date: "2026-10-02"
lang: en
---

Origami's history supports making hardware descriptions, calibration and model
selection more modular. In the recurring-change view, **76 of 110 commits changed
multiple Origami files**. Even after excluding tests, baselines and build files
from the file count, **58 of 110 changed multiple production files**. The most
frequently changed file is `src/origami/gemm.cpp`; hardware definitions, public
types and Python bindings also change together repeatedly.

The design objective is **zero edits to established core code when adding another
instance of an already supported extension**. A single new calibration or hardware
profile can meet that objective once discovery, validation and packaging support
it. A new workload, instruction behavior or shared invariant can require core
changes. Counting every feature as “one new file” would obscure those differences.

This report extends the [original analysis](design-analysis-2026-10-01.html),
[design proposal](design-followup-2026-10-02.html), and
[45 examples](design-examples-2026-10-02.html). Measurements come from local Git
history; the proposed extension architecture has not been implemented.

## What was measured

The analysis uses source version `413bdefb94ab43c65c944a345c7fdae123f53827` and an
inclusive cutoff of 2026-10-02, using UTC committer dates. The checkout is not
shallow. There are **116 non-merge commits touching `shared/origami`**, spanning
2025-09-16 through 2026-09-29, and **61 tracked files at the selected source version**.
The untracked reports and example programs created in this conversation do not
enter the measurements.

Four measures answer different questions:

| Measure | Meaning | What it does not establish |
| --- | --- | --- |
| File frequency | Number of selected commits touching a path, once per commit | Number of defects, difficulty, or whether an edit was necessary |
| Line churn | Added plus deleted text lines | Semantic amount of change; formatting and saved-output files can dominate |
| Change breadth | Distinct Origami paths touched by one commit | Minimum files needed for one feature; a commit may bundle multiple changes |
| Co-change | Number of commits touching both files | A required dependency or proof that one edit caused the other |

Commits are the observed change unit. Many subjects include pull-request numbers,
but this is not a reconstructed issue or pull-request analysis. Work split across
commits is counted separately; unrelated edits in a single commit stay together.
Repository-wide file counts include the whole selected commit and are therefore
context, not automatically Origami integration requirements.

The **recurring view** excludes six explicitly identified structural/mechanical
commits: standalone extraction, the major refactor/revert/reapply cycle, Python
layout restructuring, and line-ending normalization. It retains all other changes,
including substantive reversions and broad model changes. This filter reduces
known noise but is not a classification of every remaining commit as a small
feature. The unfiltered and recent views are shown alongside it.

## Which files change most often?

![Figure 1. File-touch frequency for the ten leading paths that still exist at the selected version. Counts use the 110-commit recurring view.](archive/churn/frequency.svg)

All paths below are relative to `shared/origami`. “180 days” means 2026-04-06
through 2026-10-02 inclusive and contains 41 commits, without structural filtering.
“Churn” uses the recurring view and counts added plus deleted lines.

| Current path | Recurring commits | Last 180 days | Line churn |
| --- | ---: | ---: | ---: |
| `src/origami/gemm.cpp` | 36 | 14 | 6,439 |
| `include/origami/hardware.hpp` | 29 | 15 | 1,190 |
| `include/origami/types.hpp` | 22 | 11 | 644 |
| `src/origami/hardware.cpp` | 22 | 13 | 631 |
| `tests/test_origami.cpp` | 22 | 13 | 1,501 |
| `python/src/origami/bindings.cpp` | 21 | 13 | 657 |
| `src/origami/origami.cpp` | 19 | 11 | 2,279 |
| `CMakeLists.txt` | 17 | 7 | 427 |
| `include/origami/gemm.hpp` | 15 | 7 | 1,107 |
| `src/origami/streamk.cpp` | 14 | 8 | 274 |
| `include/origami/heuristics.hpp` | 9 | 7 | 745 |
| `src/origami/heuristics.cpp` | 9 | 6 | 886 |

The first ten rows are the leading current paths by recurring frequency; the two
heuristic files are included because they are relevant to calibration extensions.
The deleted `src/origami/utils.cpp` also had 16 recurring touches, but is excluded
from the current-file chart. All historical paths remain in [files.csv](archive/churn/files.csv).
Renamed paths are not combined, so current Python binding counts exclude its old
`python/origami_module.cpp` spelling.

The practical reading is specific: GEMM implementation changes are common, while
hardware and public representations repeatedly require maintenance. This matches
the source-level finding that public records and architecture switches carry
multiple responsibilities. Churn alone is not a reason to split a file; the
responsibilities that change independently determine useful boundaries.

### Why line churn alone would mislead

In the recurring view, ranking-baseline files account for **74,497 of 117,167
changed text lines: 63.6%**. Only eight recurring commits touched those baseline
paths. A large saved-output update can outweigh many small implementation changes.

| File category | Recurring changed lines | Recurring commits touching the category |
| --- | ---: | ---: |
| Ranking baselines | 74,497 | 8 |
| C++ core headers/implementation | 24,875 | 90 |
| Tests, excluding baselines | 15,037 | 58 |
| Python interface/binding implementation | 1,567 | 25 |
| Build and packaging | 718 | 19 |
| Documentation and other files | 473 | 15 |

Category commit counts overlap because one commit can touch multiple categories.
“Production files” in the breadth analysis below means C++ core plus Python
interface/bindings; it excludes tests, baselines, build/packaging and documentation.
These are path-based categories, defined exactly in the analysis script.

## How broad is a typical change?

![Figure 2. The distribution of Origami files per commit, including tests and build files. Recent breadth is higher in this sample; the chart does not establish its cause.](archive/churn/breadth.svg)

| History view | Commits | Median Origami paths | 90th percentile | Multiple Origami paths | Multiple production paths |
| --- | ---: | ---: | ---: | ---: | ---: |
| All current-directory history | 116 | 3 | 11 | 82 / 116 (70.7%) | 64 / 116 (55.2%) |
| Recurring, six exclusions | 110 | 3 | 9 | 76 / 110 (69.1%) | 58 / 110 (52.7%) |
| Last 180 days | 41 | 4 | 12 | 33 / 41 (80.5%) | 26 / 41 (63.4%) |
| Last 90 days | 22 | 4.5 | 11 | 19 / 22 (86.4%) | 13 / 22 (59.1%) |

The last 90 days run from 2026-07-05 through 2026-10-02 inclusive. The median
production-file count is two in the recurring view and three in both recent
views. The percentile uses the nearest-rank definition.

These results answer the user's practical question: **multi-file changes are
common, and tests do not explain all of the spread**. They do not show that every
edit is unnecessary, or that the architecture is getting worse. Recent windows
contain a different mix of features and only 22 or 41 commits.

In the recurring view, **56 of 110 commits also touched paths outside Origami**.
Among those same selected commits, `ContractionSolution.cpp` changed 21 times,
`ContractionSolution.hpp` 14, TensileLite's serialization `PredictionLibrary.hpp`
10, and its runtime `PredictionLibrary.hpp` 8. Those associations identify consumer
boundaries worth inspecting; some commits also contain unrelated repository work.

## Which files tend to change together?

![Figure 3. Co-change counts among seven frequently changing production files. Each diagonal is the individual file frequency; other cells count commits touching both paths.](archive/churn/cochanges.svg)

The denominator matters. “B given A” is the fraction of commits touching A that
also touch B. It differs from the reverse fraction. The final column checks whether
a pair still recurs after restricting to commits touching at most ten Origami
paths; the base counts already exclude the six structural commits.

| File A | File B | Together | B given A | A given B | Together in ≤10-path commits |
| --- | --- | ---: | ---: | ---: | ---: |
| `hardware.hpp` | `hardware.cpp` | 19 | 19/29 = 65.5% | 19/22 = 86.4% | 16 |
| `types.hpp` | `gemm.cpp` | 15 | 15/22 = 68.2% | 15/36 = 41.7% | 11 |
| `gemm.hpp` | `gemm.cpp` | 13 | 13/15 = 86.7% | 13/36 = 36.1% | 7 |
| `hardware.hpp` | `bindings.cpp` | 12 | 12/29 = 41.4% | 12/21 = 57.1% | 8 |
| `types.hpp` | `bindings.cpp` | 10 | 10/22 = 45.5% | 10/21 = 47.6% | 6 |
| `gemm.cpp` | `streamk.cpp` | 9 | 9/36 = 25.0% | 9/14 = 64.3% | 4 |

Header/implementation co-change can be normal C++. The more informative pattern
is a domain addition spreading through hardware representation, model code and
bindings. The pairs remain visible in smaller commits, so large refactors alone
do not explain them. Still, this is association. Inspecting the actual patches is
necessary before recommending an abstraction.

The full [cochanges.csv](archive/churn/cochanges.csv) includes pairs with support of at
least three commits, both directional fractions, their intersection-over-union
fraction (Jaccard), and recent support. Low-support pairs are omitted to avoid
presenting one coincidence as a recurring pattern. Pairs involving old paths have
different exposure periods; no statistical significance or predictive model is
claimed.

## What actual commits show

These examples were selected to compare different kinds of change. They are
illustrative case studies, not a random sample or an exhaustive feature taxonomy.
The production column counts C++ core and Python interfaces only. Tests are useful
evidence and should not be removed to make a change appear narrower.

| Commit and change | Origami paths | Production paths | Whole repository paths | Design implication |
| --- | ---: | ---: | ---: | --- |
| `e8699d273ed` — add gfx1200 support | 7 | 3 | 7 | Architecture data crosses a header, implementation and Python binding. A supported-family hardware profile is a good additive-extension target. |
| `053fdab089a` — add gfx1250 support | 7 | 4 | 7 | Also changes GEMM conversion behavior. New hardware support is not always just a constants file. |
| `d943990b656` — add `cluster_dim` | 5 | 3 | 8 | A new public field propagates into equality/hash/validation, binding, diagnostics, serialization and tests. |
| `2fb6827e5d7` — add `problem.num_cus` | 18 | 12 | 23 | A shared execution-budget invariant affects several models. Normalize the effective budget once, but expect work to implement the new semantic capability. |
| `700aae07183` — attention model | 28 | 14 | 28 | A new workload crosses types, models, interfaces and tests. A future model module needs a suitable workload contract before it can be additive. |
| `2f98ea05f4f` — add TF32 kernel weights | 1 | 1 | 7 | Origami already localizes some tuning changes, but they edit an existing compiled table and may accompany consumer changes. |
| `b23c0143e7f` — introduce subtile rejection | 5 | 5 | 12 | A new rejection capability required representation and model changes. |
| `0751e6fbcb7` — adjust that rejection rule | 1 | 1 | 1 | Once the capability existed, a follow-up rule change was already local. This is the distinction the open-closed proposal should preserve. |
| `97bfcee1300` — replace a hybrid-mode table with a learned rule | 4 | 3 | 6 | An algorithm change needs a policy implementation, not just data serialization. |
| `b20a30d92ed` — broader kernel-parameter selection | 21 | 11 | 28 | Seven ranking baselines contribute to breadth; they do not explain the eleven production paths. |

Use `git show <commit> -- shared/origami` to inspect a case, or consult the retained
[commit inventory](archive/churn/commits.csv) and [per-commit file evidence](archive/churn/evidence.json).

### A hardware addition that mostly repeats an existing model

In `e8699d273ed`, gfx1200 is added to the architecture enum, string conversions,
constants and instruction map in `hardware.hpp`. `hardware.cpp` adds it to switches
for CU interpretation, XCD count, cache capability and native TF32. The Python
binding gets another enum value. The other four paths supply documentation and
test/baseline coverage.

That is repeated registration of one architecture identity across representations.
Moving already-understood facts into a validated hardware profile would remove
much of this repetition. It would not remove the need to validate instruction
latencies or benchmark the model on that GPU.

In contrast, `053fdab089a` also changes GEMM conversion-cost conditions when adding
gfx1250. That behavioral change is evidence against promising that *every* new
architecture can be enabled with one profile file.

### A new field is not automatically a new extension

In `d943990b656`, `cluster_dim` is added to `config_t`, equality, hashing and
validation. Python gains a binding; the GEMM source change in that commit adds
diagnostic logging. A consumer serialization path and tests also change.

This demonstrates representation spread, but it does not show that each of those
files gained a new independent algorithm. A single schema can generate repetitive
bindings and value operations when their meanings are defined. The model's use
of a new field, and its compatibility consequences, still need human design.
Replacing all typed fields with an unvalidated property dictionary would merely
move those obligations into runtime code.

## What “open for extension, closed for modification” should mean here

For Origami, the open-closed principle means **adding another supported policy,
profile or adapter without editing the established prediction and ranking core**.
It is relative to an extension category. The team first implements that category's
contract; subsequent additions use it.

The planner mental model helps: a database can accept another statistics profile
without rewriting its optimizer, but a new operator or query semantic may require
new logic. Similarly, another calibration record and a new attention workload
are different classes of Origami change.

Count three things separately in future changes:

1. Existing core production files edited.
2. New extension production files added, plus composition/build declarations.
3. Tests, fixtures, baselines and documentation changed.

The useful target is zero for the first count on routine extensions. A patch that
edits one giant registry file is physically small but still modifies the central
implementation. A patch that adds a model, its tests and a composition entry can
honor the principle without being literally one file.
Future profile files must count as production data in this accounting, and
generated outputs must be reported separately rather than hidden from reviewers.

| Extension category | Proposed addition after the enabling architecture exists | Existing core edits expected? | Can one hand-authored production file suffice? |
| --- | --- | --- | --- |
| New calibration values for supported predicates and coefficients | `profiles/calibration/<profile>.json` | No | Yes, with established discovery, schema, resolver and packaging. Tests/measurement evidence still count separately. |
| Another GPU using already modeled instruction/capability behavior | `profiles/hardware/<architecture>.json` | No | Potentially. The new API needs a validated extensible architecture ID; a closed enum otherwise still needs edits. |
| Backend conversion using existing workload/kernel contracts | Adapter module owned with the backend | No analytical-core edits | Often one source module, but its build/composition declaration and tests may be separate files. |
| Another predictor for the same workload and fixed-plan contract | Predictor implementation plus explicit selection/composition | No ranking/planning-core edits | Not guaranteed. A source file, build entry and tests are a reasonable extension unit. |
| Another launch policy within existing plan semantics | Planner-policy module plus composition entry | No predictor edits | Not guaranteed; capability and resource validation remain shared. |
| New workload, reduction semantics, or instruction behavior | New versioned semantic capability and implementation | Sometimes yes | No defensible general promise. This changes what the core understands. |
| Bug fix to a shared invariant | Correct the established implementation | Yes | The principle must not prevent repairing incorrect behavior. |

### Edit breadth is not behavioral reach

A new calibration file can satisfy the zero-core-edit target and still change
rankings across a workload family. Conversely, a mechanical interface change may
touch many files without intentionally changing predictions. Report these two
dimensions separately:

- **Edit breadth:** core files modified, extensions added, build/composition
  changes, and test/baseline changes, as defined above.
- **Behavioral reach:** affected workload and architecture predicates, model/profile
  revision, before/after selected candidates, and measured selection regret where
  GPU timings are available. Without those timings, ranking changes are evidence
  of changed behavior, not proof of improved performance.

Each extension should carry regression coverage for agreed important workload
groups and a broader declared sample. Report severe regressions separately from
average improvement. The goal is fewer required core edits with explicit regression
accountability, not a promise that one new file has only local effects. Historical
churn measurements do not establish the size of that behavioral impact.

Before accepting the one-file extension design, resolve these questions:

1. Who defines the workload groups that must not regress, and the allowed latency
   penalty within each group?
2. How will overlapping profiles declare applicability and precedence so adding a
   file cannot silently replace a broader set of predictions than intended?
3. What ranking comparisons and measured GPU results are required to accept a
   profile, and how is insufficient coverage reported?
4. Can a caller identify and restore the previous model/profile version without
   changing core code?

### Concrete target: adding one calibration file

The one-profile-file promise applies to a new profile-aware API. Existing callers
that select hardware through a closed enum do not automatically gain a way to name
new architectures. Keep their supported mappings explicit; provide the extensible,
validated profile-ID interface for new additions.

Today, adding a supported kernel's tuning values can require editing a table in
`heuristics.cpp`. After the profile boundary exists, the hand-authored production
diff can instead be:

```text
+ profiles/calibration/gfx942-example.json
  src/origami/heuristics.cpp       unchanged
  include/origami/types.hpp        unchanged
  python/src/origami/bindings.cpp  unchanged
  ranking and prediction code     unchanged
```

An illustrative record, consistent with the small
[draft calibration schema](archive/origami-calibration.schema.json), is:

```json
{
  "id": "tile-weight",
  "priority": 10,
  "match": {"architecture": "gfx942", "workload": "gemm"},
  "patch": {"weight_tile_total": 1.0}
}
```

This is a rule fragment, not a complete profile document or a measured calibration.
The complete file also needs schema version, profile/model IDs and revisions,
and evidence appropriate to the profile format. Production measurement metadata
requires extending the illustrative schema; its current `illustrative` marker
must not be represented as fitted data.

The stable resolver validates the file, applies sparse overrides in a defined
order and records the chosen profile revision. Unknown coefficients and unsupported
predicates are errors. Adding a *new kind* of predicate is a capability change,
not a routine data addition disguised as one.

### The discovery and packaging work must be real

A one-file extension is not complete if someone must quietly add its filename to
a central registry, CMake list, Python enum and installation manifest afterward.
That was exactly the pattern the hardware commit exposed.

For data profiles, establish a bounded profile directory and a deterministic
configure-time inventory generator. It validates every profile, rejects duplicate
IDs, sorts by stable ID, and produces the runtime inventory plus installation
inputs from the same discovered set. Generated files are build outputs, not extra
hand-maintained registries. The workflow must rerun configuration when a file is
added; if discovery uses CMake `CONFIGURE_DEPENDS`, test that behavior with the
supported generators. Build and installed-package tests must agree on the set of
profiles. This is proposed infrastructure, not something the current CMake file
already does.

Avoid unrestricted startup filesystem searches and silent plugin registration
through static constructors. They make loading order, missing files and static
library dead stripping harder to diagnose. For executable predictors and adapters,
explicit composition is a reasonable small integration edit. A versioned binary
plugin system is substantially more work and is not justified solely by a goal of
reducing the file count.

`tag_invoke` does not change these conclusions. It can support a narrow generic
C++ conversion, but does not supply profile discovery, installation, calibration
semantics, Python support or stable binary boundaries. The earlier recommendation
for named adapters, model objects and versioned data remains appropriate.

## A migration tied to the observed churn

| Step | Existing work required once | Later change that becomes narrower | Acceptance evidence |
| --- | --- | --- | --- |
| 1. Separate hardware facts from discovery and capability behavior | Split the large hardware representation; define validated architecture/profile IDs and legacy enum mapping | Another device in an already-supported family becomes a profile addition | Replay equivalent profiles; test unknown IDs; verify installed discovery; compare existing predictions under identical facts |
| 2. Make calibration a versioned input | Implement sparse patches, deterministic conflicts, immutable resolution and profile inventory | Another coefficient set avoids edits to `heuristics.cpp`, public types and bindings | Generic schema/resolution tests discover the new file; baseline review and independent hardware evaluation remain required |
| 3. Establish a fixed-plan predictor contract | Separate planning from prediction; make rejection and model capabilities explicit | Another predictor or launch policy becomes an independent module | A second implementation is composed without editing established predictor/ranker code; check plan validity and callback behavior |
| 4. Own backend translation at the boundary | Centralize each backend conversion and define a small supported Python schema | Consumer changes stay in the appropriate adapter instead of spreading through core records | Field-completeness, identity, Python parity and real consumer integration checks |
| 5. Track future extension breadth by category | Reviewers label changes as profile, adapter, predictor, semantic capability or bug fix | A fair before/after comparison becomes possible | Report existing-core edits separately from new modules, tests, generated data and build composition |

Use the history as a baseline rather than a numerical target for every commit.
The current median of three total Origami paths includes legitimate tests and
documentation. The experiment to aim for is narrower: after the enabling work,
add a second calibration profile with zero existing production-code edits, then
add a second predictor with zero edits to established ranking and prediction
implementations. If either needs hidden registry changes, the extension boundary
is incomplete or the file-count promise should be revised.

There is no need to prebuild every conceivable extension framework. Start with
calibration and hardware profiles because the history supplies repeated examples.
Use actual second implementations to establish the necessary predictor and adapter
interfaces. New global invariants, such as CU budgets, should remain explicit
cross-cutting design changes when their semantics require it.

## Evidence, exclusions and reproducibility

The [analysis script](archive/churn/analyze.py) and [figure generator](archive/churn/figures.py) use
the Python standard library and Git. They retain [JSON evidence](archive/churn/evidence.json),
[per-file CSV](archive/churn/files.csv), [co-change CSV](archive/churn/cochanges.csv),
[commit CSV](archive/churn/commits.csv), and the three standalone SVG figures linked above.
The HTML embeds the figures and styling for offline reading; links to source/data
files require the repository checkout.

The [verification script](archive/churn/verify.py) cross-checked every one of the 116
per-commit path and line records against a separate `git log --numstat` query.
All matched. Recurring file frequencies, line totals, co-change denominators and
breadth totals also reconciled. Document checks verified local links and anchors,
three embedded chart assets, and valid SVG structure. These checks validate the
reported measurements and artifacts, not a claim that the proposed architecture
will improve measured engineering productivity.

| Excluded from recurring view only | UTC committer date | Origami paths | Reason |
| --- | --- | ---: | --- |
| `f064f26117e` | 2025-09-16 | 18 | Extraction from TensileLite into `shared/origami` |
| `283f438877a` | 2025-12-09 | 34 | Major refactor |
| `b3055edfdf4` | 2025-12-17 | 34 | Revert of that refactor |
| `92d85e8f214` | 2025-12-18 | 32 | Reapply refactor with fixes |
| `5712cdd6641` | 2026-01-22 | 16 | Python packaging/layout restructuring |
| `85eb6366a3b` | 2026-03-04 | 9 | Line-ending normalization |

Git selection uses `--full-history --no-merges` at the fixed revision. Each selected
commit is compared with its parent using rename detection disabled. Additions,
deletions and both sides of moves are therefore path changes; no attempt is made
to infer semantic file lineage. Pre-extraction TensileLite history is outside this
window. That prevents claiming a complete lifetime history of the underlying
algorithms. Binary entries do not contribute line counts; outside-Origami files
are inventoried by name only.

All added/deleted line counts are textual Git counts with whitespace changes
included. Excluding six known structural commits does not remove every formatting
change. Existing-file frequency is not normalized by file age or size, and recent
co-change may be influenced by model expansion. Tests and baseline updates are
shown separately rather than classified as accidental coupling.

From the repository root:

```sh
python3 shared/origami/docs/archive/churn/analyze.py --ref 413bdefb94ab43c65c944a345c7fdae123f53827 --as-of 2026-10-02
python3 shared/origami/docs/archive/churn/figures.py
python3 shared/origami/docs/archive/churn/verify.py
pandoc shared/origami/docs/churn-analysis-2026-10-02.md --standalone --embed-resources --toc --toc-depth=2 --resource-path=shared/origami/docs --include-in-header=shared/origami/docs/archive/design-followup-style.html -o shared/origami/docs/churn-analysis-2026-10-02.html
```

These commands inspect history and regenerate documentation evidence. They do not
change runtime code, implement the extension architecture or measure GPU performance.
