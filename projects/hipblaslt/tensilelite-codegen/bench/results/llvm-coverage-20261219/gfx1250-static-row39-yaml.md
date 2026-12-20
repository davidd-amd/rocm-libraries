# Selecting the pinned gfx1250 Equality row 39

The generator routes the original 96-CU HHS Equality catalog through `--emit-k0-yaml` and returns one of the existing compact row 39 requests. The caller supplies the resolved grid and the 216-byte launch ABI. The app reads the exact catalog row, reuses the existing request and emitter, and leaves selection for other gfx1250 rows closed.

## How the source selects the row

In the native library path, `LibraryIO` copies `IndexOrder` and `ExactLogic` into the Equality matching table. `MatchingLibrary` uses `[2,3,0,1]` to map the four key positions to `FreeSizeA`, `FreeSizeB`, `BatchSize`, and `BoundSize` in that order. The C++ host looks up the lower bound and compares the complete key. An exact lookup for `[64,24,128,192]` returns solution 39. The `0.0` is the stored score. `Solutions` row 39 carries UID `0uZr0wJGaNrA`. The same source has one exact entry for this shape and no range table.

```yaml
ArchitectureName: gfx1250
CUCount: 96
LibraryType: Equality
IndexOrder: [2, 3, 0, 1]
ExactLogic:
  - [[64, 24, 128, 192], [39, 0.0]]
```

The excerpt shows the matching key. The reader checks the complete pinned YAML by its SHA-256, then checks the reported index, UID, CU count, table type, property order and unique match. The file identity binds the writer fields outside the current reader, including `CustomKernel.args`. A reserialized or edited catalog needs qualification as a new source. `RangeLogic` remains outside this slice.

## Fields and launch ABI

| Source field | Row 39 contract |
| --- | --- |
| Inputs and output | FP16 A/B/C/D with FP32 accumulation. A contiguous in M and B contiguous in K. Compact batch pitches 12,288 for A, 4,608 for B, and 1,536 for C and D. |
| Geometry | `ISA: [12,5,0]`, `WorkGroup: [32,4,1]`, wavefront 32, macro tile 64×32, DepthU64, WMMA `[16,16,32,1]`, `MIWaveTile: [2,1]`, `MIWaveGroup: [2,2]`, PGR2. |
| Work assignment | `TileProcessingStrategy: StreamK`, `WorkAssignment: StaticGrid`, `StreamKAtomic: 0`, `GlobalSplitU: 0`, `LocalSplitU: 1`. |
| Packet | The native assembly has 41 ordered argument fields in 216 bytes. Flags are at byte 64, six schedule words at bytes 72–95, and the FP32 workspace pointer at byte 104. The fixture uses active alpha and beta with bias, scale and activation disabled. |

The native host resolves its workspace policy after it has selected the solution. At 696,320 bytes available or more it uses grid85 and 57 producing peers. At 696,319 bytes or less it uses grid128 and whole batches. The app receives that choice through `--static-grid`; the catalog and the CLI do not calculate a new grid.

## Existing API and CLI

```cpp
const auto request = tensilelite::app::load_k0_yaml(
    catalog_path, 39,
    tensilelite::app::k0_yaml_output::gfx1250_static_grid85,
    tensilelite::app::k0_yaml_launch_abi::v3_216);
const auto generated = tensilelite::kernel::generate(request);
```

```bash
gen=build/generator-llvm-ordinary
"$gen" --inspect-k0-yaml "$catalog" --static-grid 85
"$gen" --emit-k0-yaml "$catalog" --target gfx1250 --output grid85.s \
  --solution-index 39 --launch-abi standalone-v3-216 --static-grid 85
"$gen" --emit-config k0-64x32-wmma32-static-row39-grid85-compact --target gfx1250 --output named85.s
cmp grid85.s named85.s
```

Use `128` and the corresponding named request to test the fallback. The two app IDs are 44 and 45. The source solution stays 39. A caller using grid85 supplies the FP32 workspace and flags expected by that packet. A caller using grid128 launches the whole-batch packet.

## Rejected requests

Rows 30, 38, and 40 have their own exact keys in the same native catalog, including N24 and K992 for row 40. Although these are valid library rows, they fall outside the single admitted shape. Changing the UID or supplying another catalog fails the source pin. The CLI checks the requested grid, index, explicit ABI, output target and conflicting tuning modes before publishing an output file.


## Verification

Both device LTO modes pass. Each inspection accepts row 39 and rejects the 120 other solutions in the pinned catalog. Both YAML routes produce byte-identical assembly and linked images to their existing named profiles. The 41-field packet matches the native main. Both bounds-checked replays match all 196,608 D values per grid and 116,736 peer workspace values at grid85. Every malformed packet leaves D untouched. Thirteen CLI rejection cases each produce no file. Regression holds compare 13 earlier accepted assemblies and seven catalog inspection results per mode across ordinary and gfx950 dynamic Stream-K inputs.

Supplemental checks compare gfx942 split-K row 327 and grouped HHS row 59 before and after. Both their assembly and inspection output match in each device LTO mode.

The YAML reader reuses the existing GPU mapper, code emitter, and simulator fixture.

[Named profiles and launch contracts](gfx1250-static-row39-compact.md)
[CPU selection receipts](gfx1250-static-row39-yaml.tsv)
[GPU comparison recipe](gfx1250-static-row39-device.md)
