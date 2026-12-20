# gfx90a alpha/beta-only grouped kernels at DepthU64

Six 110CU GridBased solutions use the existing compact K1 packet and
32×32 MFMA16 builders. The YAML selector passes DepthU64 to the same
typed request and reduction used for DepthU32. The 104-byte launch
packet still has 22 fields. Packed records use an 88-byte stride after
the workgroup table, and external records use 196 bytes. All six rows
use 256 workitems, prefetch 2, one split, and scalar output stores.

| Catalog suffix under `aldebaran/110CU/GridBased` | Index | `--operand-layout` |
| --- | ---: | --- |
| `aldebaran_Cijk_Alik_Bljk_{HSS,HHS}_BH_GG.yaml` | 126 | `b-k` |
| `aldebaran_Cijk_Ailk_Bljk_{HSS,HHS}_BH_GG.yaml` | 86 | `a-free-b-k` |
| `aldebaran_Cijk_Ailk_Bjlk_{HSS,HHS}_BH_GG.yaml` | 90 | `a-free` |

All 12 generated images match the pinned writer's launch metadata.
Named, catalog, and repeat generation match byte for byte through
linking. Each image passes ten packed and external CPU dispatches,
including a mapped prefix, a 129-record group, and batched tails. Each
checks 60,010 D values and 87,280 padding slots and detects shifted A
on both routes and a wrong packed stride. The four A-free writer
references use a 32-byte prefix on A and B to cover original edge loads.
The K/K writer references and all LLVM images use standard allocations.

The pinned sample now admits 24 of 2,200 rows in each LTO build. All
36 comparisons of the previous 18 sources and 14 cross-target named
comparisons retained their exact assembly. Five CTests passed in each
LTO build, covering the gfx90a K0 kernel and the gfx90a and gfx942 K1
catalog and kernel checks. GPU timing is open.

Use the source and tooling from the [compact proof](gfx90a-k1-compact.md).
For each file and index above, emit with `--emit-k1-yaml`,
`--launch-abi standalone-v3-104`, and `--solution-index INDEX`. The
matching named request takes `--operand-layout LAYOUT --depth-u 64`.
The replay takes `--gfx90a-k1-compact f16|f32 LAYOUT`. Use `f16` for HHS
and `f32` for HSS. [Catalog, writer, and generated artifact hashes](gfx90a-k1-compact-depth64.tsv)
