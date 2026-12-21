# Forty-two gfx942 compact M/K rows reuse existing LLVM programs

Forty-two exact FreeSize HHS/HSS sources select 30 existing compact programs per LTO build. The app pairs HHS and HSS source UIDs at each index and checks their precision, tile, depth, read widths, scalar store/remap policy, LDS buffering and native register/cache flags. The pinned writer rows specify `SourceSwap=true`. The schedule check accepts that source setting for these exact UIDs and selects the same LLVM program as their verified peers. Both packed and external LLVM launches use the existing 22-field, 104-byte v3 ABI.

| DepthU | Row indices per precision |
| --- | --- |
| 32 | 87, 88, 89, 90, 94, 106, 107 |
| 64 | 256, 257, 258, 259, 263, 275, 276 |
| 128 | 408, 409, 410, 411, 414, 422, 423 |

The rows use FP16 A/B with A contiguous along M and B along K, FP32 accumulation and FP16 C/D for HHS or FP32 C/D for HSS. The pinned `aquavanjaram_Cijk_Ailk_Bljk_{HHS,HSS}_BH_GG_UserArgs.yaml` files come from catalog revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original writer is `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` and ROCm 7.2.4. [Exact UIDs and linked image hashes](gfx942-k1-compact-source-swap-native.tsv)

All 42 originals match both LTO modes on the ABI and scalar CPU results for the 88-byte packed and 196-byte external records. The shared fixture covers batched odd strides, K boundaries, tile edges, beta, seven-workgroup prefixes, D padding and unchanged launch records. Shifted A in the second record and the wrong 124-byte packed stride exercise rejection. Each shape matches 41,722–45,274 D values and preserves 45,516–49,068 padding slots per image and route.

Fourteen originals and all generated images pass with ordinary allocation bounds. The other 28 originals pass on both routes with the writer fixture's 32-byte A/B prefix and suffix. Their ordinary-allocation failures are retained per row. Twenty-four first hit a four-byte subrequest at `0x100fffffe` using `buffer_load_dwordx4`. Four first hit a four-byte subrequest at `0x1014ffffe` using `buffer_load_dwordx2`. These are CPU correctness checks. Device measurements remain pending.

Both LTO selector runs compare all 25,741 rows in the 42-file pinned census. Against the `34cbc04ea79` baseline, the accepted count grows from 559 to 601 through these 42 UIDs. All 42 prior accepted selections in the two affected files preserve assembly bytes. The selected outputs match all 30 existing assembly and linked-image hashes per LTO. Each alias rejects the full packet, and the compact catalog tests reject altered UID, widths, SourceSwap, store/remap, LDS, tuning and mapping. The patch also applies cleanly to the separate 573-row source composition. With these disjoint catalog entries that composition is expected to admit 615 rows. [Selector, image and compact test receipts](gfx942-k1-compact-source-swap-checks.json)
