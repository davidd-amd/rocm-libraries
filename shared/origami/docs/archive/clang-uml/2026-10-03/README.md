# Clang-UML evidence — October 3, 2026

The permanent collector correction succeeded on Origami: 22 compiler replays,
exit code 0, empty analyzer diagnostics, no truncated output, and a 43,492-byte
PlantUML document. The diagram contains 84 named type declarations, including 52
under `origami::`. These are diagram entries, not a public-API inventory.

Return to the [main report](../../../design-analysis-2026-10-01.html#clang-uml).

## What changed

The SWC collector now queries `/opt/llvm-rtti/bin/clang -print-resource-dir`, checks
that `include/stddef.h` is readable, and passes the resolved resource directory
to Clang-UML with `--add-compile-flag`. This matches its linked Clang libraries
without hard-coding their version. Quiet mode suppresses routine progress; remaining
analyzer output goes to bounded stderr, while stdout contains only the diagram.
Four worker threads match the collector's four-CPU limit. A missing-diagram error
now identifies the exit code and diagnostic log.

The source correction is in the SWC plugin checkout at:

```text
/home/davdixon/projects/alolah/engex-marketplace-internal/.claude/worktrees/engex-experimental/plugins/sw-craftsmanship
```

The [retained patch](collector-fix.patch) records the six changed implementation,
registry, test and documentation files against SWC commit
`490d8571de30522c2380c51b05644a71e3b83436`. Unrelated worktree changes are excluded.
The run used that checkout's `tools/swc-runtime`. It did not edit the installed
plugin cache, publish a plugin release, rebuild the image, or change Origami code.
Existing cached installs need the updated source installed before using the fix;
calling the source checkout's runtime uses it immediately.

## Scope and provenance

- Origami source revision: `413bdefb94ab43c65c944a345c7fdae123f53827`.
- Origami subtree object: `7a3dbb0a7a437499485803c8fe4383829a1a25ce`, identical to
  the original analysis revision's subtree.
- Image: `sw-craftsmanship-rocm:local`, pinned to
  `sha256:3d7fe5952cf5f7f141306559a783d4210f11c341ee93dc11e3c4624b7f33cb2b`.
- Snapshot compile database:
  `sha256:5d2119a3cd5cdc50b9c7843a1b690121309a1707e1773114a00d3f47c587b8d1`.
- Diagram:
  `sha256:c0460f9593df34762a9d0044abff4c4648af8f78920e4c10d5f646dc087bb3a1`.

The live-source attempt was rejected when an unrelated report file changed during
compiler replay. The successful run built an isolated `git archive` of the tracked
Origami subtree, then replayed all 22 generated compile commands. No caller filters
or custom diagram configuration were supplied to the collector. The `[]` TU selector
in its receipt means the entire validated database, not zero parsed files.

The compiler build verified the library and public headers. Origami's test suites
and GPU performance were not exercised. The compiler-derived class view supplies
type relationships, not runtime call sequences, lifetime guarantees or ranking
accuracy. The previous failed attempt is not reclassified as successful.

## Retained files and verification

`origami-classes.puml` is a byte-for-byte copy of collector stdout and the generated
diagram. `receipt.json`, `build-input.json`, `build-evidence.json`, `config.json`,
`compile_commands.json` and `stderr.raw` preserve the corresponding records.
Absolute paths inside them identify the original temporary run; they have not
been rewritten to pretend the evidence was collected in this directory.

Run from the repository root:

```sh
python3 shared/origami/docs/archive/clang-uml/2026-10-03/verify.py
python3 shared/origami/docs/archive/clang-uml/2026-10-03/render_focus.py
```

The first command checks retained hashes, statuses, full-database coverage and
PlantUML structure without the original temporary paths or Docker. It does not
rebuild or rehash temporary replay object files. The second uses Graphviz `dot`
to regenerate the focused SVG from the raw diagram. It keeps all outgoing
`config_t` relations, with the original IDs, edge kinds and member labels; omitted
methods/scalars and unrelated types remain available in the raw PlantUML.

For a new collection, extract the tracked subtree to a fresh location, adapt the
paths in `snapshot-build-request.json` and `snapshot-collect-request.json`, and run
the corrected runtime's `build-input` followed by `build-collect`. Use fresh build,
proof and result paths; do not modify a validated source or compile database.

## Regression evidence

[The regression log](regression-tests.log) records 172 passing tests and four
opt-in image tests skipped. The Clang-UML image test was independently run
with `SWC_RUN_REAL_IMAGE_SMOKE=1` and passed; its
[collection receipt](standard-headers-smoke-receipt.json) is retained. The remaining
three image tests for other tools were not run. The Clang-UML fixture includes
`<cstddef>` and `<vector>` so header-free classes cannot mask resource lookup failures.
Shell tests also cover analyzer errors on either stream, resource-query failure,
missing resource headers, path quoting and retained failure diagnostics.
