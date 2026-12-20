# Compact batch pitches for gfx1250 Equality row 39

Row 39 matched the pinned native kernel with compact batch pitches in both device LTO builds. It is the exact 96-CU `Ailk_Bljk` HHS Equality entry for M64 N24 batch128 K192, UID `0uZr0wJGaNrA`. The new explicit profiles keep its one-tile-per-batch StaticGrid mapper and use the logical N bound for the compact B, C and D batch strides. The prior padded profiles retain their generated assembly and linked images.

| Matrix | Leading stride in elements | Compact batch stride in elements | Padded comparison stride in elements |
| --- | ---: | ---: | ---: |
| A | 64 | 12,288 | 12,288 |
| B | 192 | 4,608 | 6,144 |
| C and D, independently | 64 | 1,536 | 2,048 |

Compact profiles require exactly N24, M64, K192, and 128 batches. The batch address calculation and allocation of the 64×32 FP32 peer plane use the same builders as the padded profile. The logical width changes the source and destination matrix strides. The workspace remains a full physical tile for each producing peer.

## Host route and launch packet

| Workspace available | Route | Universal header | Six schedule words | Expected writes |
| --- | --- | --- | --- | --- |
| At least 696,320 bytes | Grid85 tree | `[1, 0, 0x401, 85]` | `[3, 0xaaaaaaab, 1, 4, 85, 128]` | 116,736 FP32 peer items and 196,608 FP16 D items |
| Up to 696,319 bytes | Grid128 whole-tile fallback | `[1, 0, 0x401, 128]` | `[3, 0xaaaaaaab, 1, 3, 128, 128]` | 196,608 FP16 D items, no peer memory needed |

Both routes have a nonnull synchronizer marker and use the native 41-field, 216-byte argument segment. Grid85 partitions 384 DepthU64 intervals among 85 workgroups, with one extra block for each of the first 44 ranks. The 57 peer workgroups publish full 2,048-element FP32 planes and the owners reset the flags. Grid128 runs one complete batch per workgroup. It needs no workspace allocation or mapped flag memory. Both routes use FP16 A/B/C/D, FP32 accumulation, active alpha and beta, and no bias, scale vector or activation.

## CPU verification

Both LTO modes match the native argument table and the independent oracle for every FP16 D cell, every expected workspace slot, and buffer guards. The grid85 replay verifies that flags reset and nonproducing planes remain untouched. The grid128 replay leaves peer memory unmapped. Padded pitches, each independently corrupted batch stride, N32, and a wrong batch count leave D untouched with inputs and peer memory unmapped. New outputs are byte-reproducible for assembly, object and linked image. The two padded assembly and linked images and all 35 earlier StaticGrid assembly outputs remain byte-identical per build.

## Public CLI and YAML boundary

```bash
build/generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-row39-grid85-compact --target gfx1250 --output row39-grid85.s
build/generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-row39-grid128-compact --target gfx1250 --output row39-grid128.s
```

YAML intake currently recognizes gfx950, gfx90a and gfx942. The only Stream-K YAML route is gfx950 Origami Prediction plus a fixed split count. It cannot describe a gfx1250 StaticGrid tree launch, and the reader has no `ExactLogic` or workspace route binding. A separate intake change needs to read the exact matching row, validate the HHS packet from its source, and take the resolved grid85 or grid128 route explicitly. The two named profiles provide those distinct routes today.

## Verify both compact profiles

Use the LLVM22 CPU test configuration from the [benchmark README](../../README.md).
Set `TL_ROCJITSU_GFX1250_ROW39_MAIN` to the pinned ELF below to check
native against the same independent oracle. Its hash and metadata
must match before replay.

```bash
ctest --test-dir "$build" --no-tests=error --output-on-failure -R '^llvm-k0-gfx1250-static-row39-'
```

[Linked images and CPU replay receipts](gfx1250-static-row39-compact.tsv)

[Select the pinned Equality source](gfx1250-static-row39-yaml.md) · [Verify and time both grids on gfx1250](gfx1250-static-row39-device.md)
