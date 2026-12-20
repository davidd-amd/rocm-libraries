# gfx90a alpha/beta-only grouped kernels with A contiguous along M

Four more 110CU GridBased row-2 solutions reuse the 104-byte K1 launch
packet, with the same 88-byte packed stride and 196-byte external
stride. They use the 32×32 MFMA16 tile, 256 workitems, DepthU32, prefetch
2, a single split, and scalar output stores. The operand layout selects
the existing scalar staging. The grouped record loaders, reduction and
alpha/beta output are shared with the first two compact solutions.

| Catalog under `aldebaran/110CU/GridBased` | `--operand-layout` | C/D storage |
| --- | --- | --- |
| `aldebaran_Cijk_Ailk_Bjlk_HSS_BH_GG.yaml` | `a-free` | FP32 |
| `aldebaran_Cijk_Ailk_Bjlk_HHS_BH_GG.yaml` | `a-free` | FP16 |
| `aldebaran_Cijk_Ailk_Bljk_HSS_BH_GG.yaml` | `a-free-b-k` | FP32 |
| `aldebaran_Cijk_Ailk_Bljk_HHS_BH_GG.yaml` | `a-free-b-k` | FP16 |

All four writer images and eight generated images match all 22 launch
argument records. The named configuration, YAML selection, and repeat
build produce identical assembly, relocatable objects, and linked
images per LTO mode. The 16-catalog sample admits 18 of 2,200 rows in
both builds. All 28 comparisons of the previous 14 admitted rows keep
identical assembly. Both the gfx90a and gfx942 catalog CTests pass with
device LTO off and on.

Each LLVM image matches the writer's results on 60,010 D values and
87,280 padding slots over ten packed and external dispatches. It detects
shifted A on both routes and detects a full-width packed record. The
original writer reaches two bytes before the A allocation in the third
packed case. Its replay supplies a 32-byte reference prefix for A and B.
The LLVM replay passes with standard allocations. GPU timing is open.

Use the same pinned source and compiler as the
[compact K/K proof](gfx90a-k1-compact.md). Select the appropriate layout
from the table. Add `--operand-layout "$layout"` to the named generator
command and append `"$layout"` after `"$cd"` in the
`--gfx90a-k1-compact` replay command. YAML emission selects the layout
from the catalog and still takes `--launch-abi standalone-v3-104`.
[Catalog, original writer, and generated artifact hashes](gfx90a-k1-compact-a-free.tsv)
