# Sixteen gfx942 M/N grouped rows share four LLVM programs

Sixteen FreeSize rows select the existing 16×16 M/N grouped program for their precision and depth. DepthU32 and DepthU64 each have an HHS program for FP16 C/D and an HSS program for FP32 C/D. A is contiguous along M and B along N. The selector checks the exact UID, source layout, input read widths, store policy, LDS buffering and launch contract.

| Precision | DepthU32 rows | DepthU64 rows |
| --- | --- | --- |
| HHS | 81, 82, 83, 84 | 259, 260, 261, 262 |
| HSS | 81, 82, 83, 84 | 259, 260, 261, 262 |

The pinned source files are `aquavanjaram_Cijk_Ailk_Bljk_{HHS,HSS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. In the 42-file sample the accepted count rises from 527 to 543 out of 25,741 entries. [Source UIDs, read widths, and linked images](gfx942-k1-am-bn-source-swap-native.tsv)

The native writers and both LLVM builds agree on all 29 records in the 144-byte v3 launch packet, including 11 preloaded words at offset zero. Both packed and external launches match 9,187 D values and preserve 44,869 padding slots per image and route. Shifted A and missing bias in the second grouped record exercise the fault checks. All four existing LLVM programs have zero scalar or vector spills and zero private memory.

The eight original rows with A read width eight use the existing `writer-slack` fixture, which supplies 32 bytes at each end of the A and B operand allocations. The strict allocation test encountered a vector load at the A boundary in the skewed seven-workgroup tail case. The other eight original images and every LLVM image pass with ordinary allocation extents. Device timing remains pending.
