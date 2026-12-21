# Six gfx942 32×32 M/N rows reuse six existing LLVM programs

The exact FreeSize HHS and HSS aliases select the existing 32×32 M/N grouped configurations at DepthU32, 64 and 128. Both use FP16 A/B, FP32 accumulation and MFMA16 on four wave64s. HHS has FP16 C/D and HSS has FP32 C/D. The existing alias helper checks the exact row index and UID, precision, geometry, depth, read widths, source swap, double LDS buffering and scalar stores.

| DepthU | Row per precision | Native A/B read widths | LLVM LDS bytes |
| --- | ---: | --- | ---: |
| 32 | 95 | 4/4 | 12,928 |
| 64 | 273 | 8/8 | 25,856 |
| 128 | 414 | 8/8 | 51,712 |

The sources are the `aquavanjaram_Cijk_Ailk_Bjlk_{HHS,HSS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` files from catalog revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Writer revision `72b46468583fbf282b8b207e756133547aefc3ad`, rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` and ROCm 7.2.4 reproduce the native references. [Exact row pins and image hashes](gfx942-k1-am-bn-32x32-source-swap-native.tsv)

Both LTO modes match the 29-field 144-byte v3 ABI, 11 preloaded words and 256-workitem geometry. Packed and external launches each match 28,595 D values and preserve 43,573 padding slots per image. The fixtures cover mixed bias and activation, strided edges, batches, reduction tails, a seven-workgroup prefix and shifted-A and missing-bias controls. The LLVM images pass with ordinary allocation extents and zero scalar spills, vector spills and fixed private bytes, including DepthU128.

Both D32 originals pass with ordinary allocations. Native HHS/HSS rows 273 and 414 require the established `writer-slack` fixture during comparison, with 32 readable bytes before and after each A/B buffer. Their unpadded replay first detects a four-byte `buffer_load_dwordx4` subrequest in `[0x100fffffe, 0x101000002)`, two bytes before the first A base `0x101000000`. The padded native and ordinary LLVM results match on both routes. Device timing remains pending.

The 42-file, 25,741-row comparison raises the accepted count from 567 to 573 and changes only the six exact row decisions. All 106 prior selections in the two affected files emit identical assembly. The six selected assemblies and linked-image hashes match the named outputs in both LTO modes. Each mode rejects all six compact-packet requests and 54 single-field mutations before emission. The new rows use the existing gfx942 catalog test fixtures. [Exact census, parity and negative-check receipts](gfx942-k1-am-bn-32x32-source-swap-checks.json)
