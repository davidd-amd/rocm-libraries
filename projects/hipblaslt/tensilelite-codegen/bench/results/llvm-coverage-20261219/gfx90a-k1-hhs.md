# gfx90a HHS grouped K1 selection

**One more real grouped solution reuses the existing K1 implementation.**
In the same 16 gfx90a grouped catalogs and 2,200 rows, the accepted
count grows from one to two. The new row is index 2 in the 110CU
GridBased `aldebaran_Cijk_Alik_Bljk_HHS_BH_Bias_GG_HAH_SAV.yaml`.

The row uses a 32×32 MFMA16 tile with K-contiguous A and B, FP16
A/B/C/D, FP32 accumulation, prefetch 2, and GSU 1. The named request
`k1-32x32-mfma16-hhs` uses the same grouped record loaders, reduction
and FP16 output code. Its 144-byte standalone v3 layout describes D
at byte 72 and C at byte 80 as FP16 pointers. Both remain eight-byte
addresses. A compile-time assertion checks the names, offsets, sizes
and alignment of the shared layout.

```sh
"$generator" --emit-k1-yaml "$hhs_catalog" --output "$assembly" \\
  --launch-abi standalone-v3 --solution-index 2

"$generator" --emit-config k1-32x32-mfma16-hhs --target gfx90a --output "$named_assembly"
```

| Check | Verified outcome |
| --- | --- |
| Generated artifacts | Catalog and named assembly, relocatable object and linked code object match byte for byte in both device LTO modes. The executable assembly and descriptor match the existing FP16 output request exactly. |
| Original packet | All 29 argument metadata entries match the rebuilt writer, including names, types, sizes and offsets. The original descriptor reports 0 while its note reports 144. LLVM reports 144 in both places. Each code object retains its own preload and user-register settings. |
| Packed and external routes | Each of the writer, LTO-off and LTO-on images passed six correctness fixtures per route, including shifted operands, batch edges, 129 records and mixed epilogues. The two malformed input controls per route were detected. |
| Argument workspace | Each image passed two guarded-workspace cases per route. The full and seven-workgroup-prefix dispatches preserve the uploaded records and both 16-byte guard regions. The prefix uses the catalog's workgroup mapping 8. |
| Regressions | Six focused K1 CTest runs, four focused K0 CTest runs, and both optional gfx90a CTest replays passed. All 102 prior assembly fingerprints matched. |

In total the three images passed 48 positive launches and detected
12 malformed inputs. Workspace refers to the grouped argument-record
allocation. The catalog row uses single-split GEMM.

Source pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, SHA-256
`85919033a5addab7edf2ea078149691df3cf96305d49b03e9ac3322950a5dc68`.
The original writer was rebuilt from
`72b46468583fbf282b8b207e756133547aefc3ad` with retained native rocisa
from `507324fffa540b53e9e2d4da45ddce57742c5417`. All code objects
use the pinned ROCm 7.2.4 LLVM tools. The patch applies to
`d044298236e`.

[Artifact and replay receipts](gfx90a-k1-hhs-selection.tsv)
