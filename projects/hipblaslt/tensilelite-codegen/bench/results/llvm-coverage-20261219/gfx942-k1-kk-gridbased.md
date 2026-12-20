# Two gfx942 grouped GridBased rows reuse the K/K kernels

HSS and HHS row 0 select the existing full-packet 16×16 MFMA16 LLVM kernels. The 22-file sample increases from 428 to 430 admitted rows out of 16,659. Both device LTO modes emit the same bytes as the respective named requests. [Writer, emitted image and assembly hashes](gfx942-k1-kk-gridbased-native.tsv)

| Original row | Solution UID | Existing LLVM request |
| --- | --- | --- |
| HSS 0 | `0uR2wA8ZhsB9` | `k1-16x16-mfma16-k-k` |
| HHS 0 | `0uR2w9zQbxV3` | `k1-16x16-mfma16-hhs-k-k` |

## Launch contract

The input catalogs are `aquavanjaram_Cijk_Alik_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/GridBased` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Both pin MFMA16 wave64, DepthU32, prefetch 2, GSU1, LocalSplitU1, source A/B read widths 4/4, global write width 1 and source StoreVectorWidth 4. The 144-byte v3 object metadata matches all 29 launch fields. The packed and external records take 124 and 196 bytes, respectively.

The pinned writer `72b46468583fbf282b8b207e756133547aefc3ad` fills the omitted `InternalSupportParams` with v3 universal arguments, custom WGM and stagger and user GSU support. It normalizes zero-count stagger to zero mapping and shift. `ContractionSolution.cpp` uses WGM1 and XCC8. For the 304-CU MI300X fixture with ordinary runtime defaults it resolves the catalog XCC-group value of -1 to 304, yielding launch words `0x00000001` and `0x4c080001`.

## CPU checks

The native images and both LLVM builds run a complete 364-workgroup grid and a 311-workgroup prefix through packed and external launch. The prefix checks a partial XCC8 chunk and verifies which output cells stay untouched. Across both routes each precision and LTO mode matches 12,554 CPU D values and preserves 25,470 padding or unlaunched slots. A shifted second A pointer is detected in each route; record workspace and D guards are checked throughout. Physical GPU results have yet to be measured.

Select either source file with its exact index and ABI. Compare the emitted assembly with the named request from the table.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --solution-index 0 \
  --launch-abi standalone-v3 --output selected.s
"$GENERATOR" --emit-config "$NAMED_REQUEST" --target gfx942 --output named.s
cmp selected.s named.s
```

With `TL_ROCJITSU_CHECK_BUFFERS=1`, run the native image and the LLVM image separately using the same profile and the symbol from each image. Set `CD=f32` for HSS or `CD=f16` for HHS.

```sh
"$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-k-k "$CD" 32 16x16 grid-based
```
