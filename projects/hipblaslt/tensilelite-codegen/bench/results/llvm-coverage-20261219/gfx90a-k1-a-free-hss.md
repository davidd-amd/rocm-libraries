# gfx90a grouped HSS with A contiguous along M

The two original HSS row-2 solutions now select the existing LLVM K1 request with the corresponding A and B layout.

| Pinned 110CU GridBased catalog | Named operand layout |
| --- | --- |
| `aldebaran_Cijk_Ailk_Bjlk_HSS_BH_Bias_GG_HAH_SAV.yaml` | `a-free` |
| `aldebaran_Cijk_Ailk_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` | `a-free-b-k` |

Both rows retain the standalone-v3 144-byte full-epilogue packet, a 32×32 MFMA16 tile, 256 workitems, DepthU32, PGR2 and scalar output stores. The existing single-split, launch mapping and argument checks still apply. DepthU64 and vector stores are outside this A-free contract. [A-free FP16 C/D layouts](gfx90a-k1-a-free-hhs.md)

The audit matched SHA-256 for all 16 source catalogs at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Exactly two of 2,200 rows were newly accepted in each LTO mode, increasing the total from four to six. Both YAML selections match their named requests, repeated generations and prior CPU-replayed artifacts byte for byte at assembly, relocatable object and linked code object stages. All four previously admitted rows have identical inspection records. The gfx90a and gfx942 catalog CTests passed in both LTO modes.

The prior audit verified all 29 argument metadata entries and matched the original writer's packed and external numerical results. The reference simulator needed eight bytes of A prefix storage for the original writer's small edge fixture. The existing LLVM named artifacts passed with the original matrix allocation and with that prefix. [Prior numerical and metadata receipt](gfx90a-k1-a-free-scope.tsv)

