# gfx942 alpha/beta-only grouped kernels at DepthU64

Rows 33, 35 and 37 in both pinned HSS and HHS FreeSize catalogs reuse
the existing 104-byte launch segment and the 16×16, 32×16 and 32×32
MFMA16 builders. The catalog supplies a reduction block depth of 64.
The launch still uses 22 fields, 88-byte packed records and 196-byte
external records. The original and LLVM kernels use A contiguous along
M and B contiguous along K, prefetch 2, WGM=1, XCC=1, zero stagger,
one split, and scalar output stores.

| Row | Tile | Original A/B read widths | D values per replay image | Padding slots |
| ---: | --- | --- | ---: | ---: |
| 33 | 16×16 | 1 / 8 | 54,730 | 92,560 |
| 35 | 32×16 | 8 / 8 | 56,746 | 90,544 |
| 37 | 32×32 | 8 / 8 | 61,802 | 85,488 |

All 12 generated images match the writer's 22 argument records and
repeat byte for byte through linking. Ten CPU dispatches per image
exercise packed and external records, WGM=1 prefix mapping, beta,
zero alpha, 129 records, batched tails, and allocation guards. Both
routes detect a shifted A pointer. The packed check detects a 124-byte
record stride. The original row-35 and row-37 fixtures need 32 bytes
of slack around a contiguous A and B allocation. Original row 33 and
all LLVM images pass with standard allocations.

Each 460-row compact catalog contains 185 DepthU64 candidates. Exactly
three pass at that depth. The three previously admitted DepthU32 rows
remain eligible. Row 34 uses a wider A load than row 33. DepthU128 rows
66, 68, and 70 need a separate staging proof. The selector also keeps
its existing tile, source-swap, mapping, and scalar-store constraints.
The two pinned pure HSS/HHS compact files both use A-free/B-K operands.

The paired full-epilogue HSS/HHS files use A contiguous along K, B
along N and the 144-byte packet with bias, scale and activation.
All 2,164 source-row decisions in those files stay identical across
both builds, including rejection of their comparable DepthU64 rows
27, 29, and 33. All 72 prior gfx90a and gfx942 grouped assembly
comparisons pass. GPU timing remains open.

Use the [pinned source and replay recipe](gfx942-k1-compact-small.md).
Select row 33, 35, or 37 in YAML. Add `--depth-u 64` to the corresponding
named request. Keep `--launch-abi standalone-v3-104` for YAML emission.
[Catalog, writer, and LLVM artifact hashes](gfx942-k1-compact-depth64.tsv)
