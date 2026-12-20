# Smaller gfx942 alpha/beta-only grouped tiles

Rows 0 and 2 in both pinned HSS and HHS FreeSize catalogs reuse the
compact grouped kernel with 16×16 and 32×16 MFMA16 tiles. The solver
passes the selected tile to the same staging, reduction, and output
builders as row 4. The 104-byte launch segment has 22 fields. Packed
records use 88 bytes and external records still use 196 bytes.

| Solution index | Tile | Workitems | Source A read width | Default named request |
| ---: | --- | ---: | ---: | --- |
| 0 | 16×16 | 64 | 1 | `k1-16x16-mfma16-compact` |
| 2 | 32×16 | 128 | 8 | `k1-32x16-mfma16-compact` |

Both source files use A contiguous along M, B contiguous along K,
DepthU32, prefetch 2, WGM=1, XCC=1, no stagger, one split and scalar
output stores. For FP16 C/D add `-hhs` before `-compact`. Row 1 shares
row 0's tile and uses a different source A read width. It remains
outside this selector. Exactly `{0, 2, 4}` are accepted in each of
the two 460-row catalogs.

All eight generated code objects match the original's 22 launch
fields and the appropriate workgroup size. Named, catalog, and repeat
generation agree byte for byte. The CPU replay compares ten packed
and external dispatches per image, including WGM=1 prefix mapping,
129 records, batched tails, and allocation guards. Both routes detect
a shifted A pointer, and the packed route detects a 124-byte stride.

| Tile | D values per image | Padding slots per image |
| --- | ---: | ---: |
| 16×16 | 54,730 | 92,560 |
| 32×16 | 56,746 | 90,544 |

The original row-2 writer has a vector read starting two bytes before
A. Its reference fixture uses a contiguous allocation with 32 bytes
of slack at each end. Original row 0 and all LLVM images pass with
standard allocations. All 64 prior grouped assembly checks matched,
including both row-4 precisions in both device LTO modes. GPU timing
is open.

Use the [row-4 recipe](gfx942-k1-compact.md) with solution index 0 or 2
and the named request above. For numerical replay, append `a-free-b-k`
and `16x16` or `32x16` after the C/D type in `--gfx942-k1-compact`.
[Catalog, writer, and generated artifact hashes](gfx942-k1-compact-small.tsv)
