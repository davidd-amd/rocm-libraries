# Eight gfx942 16×64 M/N rows share four LLVM programs

Eight pinned FreeSize rows select the existing 16×64 M/N grouped program for their precision and depth. HHS uses FP16 C/D and HSS uses FP32 C/D. Both use FP16 A/B, FP32 accumulation, MFMA16 and four wave64s. A is contiguous along M and B along N. The shared app selector checks the exact source index and UID, depth, tile, read widths, source swap, LDS buffering and store policy.

| DepthU | Rows per format | Native A/B read widths, in row order | LLVM LDS bytes |
| --- | --- | --- | ---: |
| 32 | 109, 110 | 2/8, 1/8 | 14,464 |
| 64 | 287, 288 | 4/8, 1/8 | 28,800 |

The pinned sources are `aquavanjaram_Cijk_Ailk_Bjlk_{HHS,HSS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The native writer is `72b46468583fbf282b8b207e756133547aefc3ad`, with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` and ROCm 7.2.4. [Exact UIDs and image hashes](gfx942-k1-am-bn-n64-source-swap-native.tsv)

Every pinned native and generated image passes with ordinary allocation bounds. The images agree on the 29-field, 144-byte launch ABI and 11 preloaded words. Each packed and external launch checks 28,675 correct D values and preserves 48,037 padding slots, including the mixed bias/activation, strided and tail fixtures. The shifted-A and missing-bias controls isolate the second record. Both LTO modes report zero register spills and zero fixed private bytes. Device timing remains pending.

The 42-catalog census checked 25,741 rows. The eight admissions change only their own decisions. All 98 earlier selections in the two affected catalogs emit the same assembly, and the four screened DepthU128 rows remain unselected. [Census and exact byte comparisons](gfx942-k1-am-bn-n64-source-swap-checks.json)
