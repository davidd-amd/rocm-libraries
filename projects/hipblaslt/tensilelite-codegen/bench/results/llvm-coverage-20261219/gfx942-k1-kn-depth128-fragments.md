# Ten gfx942 DepthU128 rows reuse the grouped fragment builder

Six 64×32 and four 32×64 FreeSize rows map to four HHS and BBS configurations. Each uses the same grouped launch and MFMA fragment builders as the earlier smaller-depth rows. The pinned sample grows from 444 to 454 verified solutions. [Native and LLVM artifact hashes](gfx942-k1-kn-depth128-fragments-native.tsv)

| Tile | Precision | Original one-bank rows | Original two-bank rows |
| --- | --- | --- | --- |
| 64×32 | HHS | 497, 896 | 814 |
| 64×32 | BBS | 53, 452 | 370 |
| 32×64 | HHS | 751 | 813 |
| 32×64 | BBS | 307 | 369 |

The source files are `aquavanjaram_Cijk_Alik_Bjlk_{HHS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Native captures use writer `72b46468583fbf282b8b207e756133547aefc3ad`. The exact row and UID select wave64 MFMA16, 256 threads, two column fragments per wave, DepthU128, prefetch 2, scalar stores, GSU1, LocalSplitU1 and raw MultipleBuffer. A is K-contiguous and B is N-contiguous. The selector checks the source’s 8/8 read widths and its exact cache, mapping and `1LDSBuffer` settings.

| Tile | Native LDS, one bank | Native LDS, two banks | Generated LDS, two banks | Generated headroom below 64 KiB |
| --- | ---: | ---: | ---: | ---: |
| 64×32 | 27,648 B | 60,416 B | 60,416 B | 5,120 B |
| 32×64 | 26,624 B | 59,392 B | 61,952 B | 3,584 B |

Both shapes cover 2,048 output cells per tile with four waves and have a 32,768-byte bank stride. The shared builder adds 8 padding bytes per 128 bytes of A and 32 per 128 bytes of B. Rotating the tile moves 8,192 raw bytes from A to B, which raises the padded payload and total allocation by 1,536 bytes. Both original schedules match the same generated two-bank configuration in CPU replay. Hardware timing remains unmeasured.

## CPU proof

Both LTO builds use Clang 20.1.2 and ROCm 7.2.4 AMD LLVM 22. The 144-byte v3 packet matches all 29 fields. Both images preload 11 words at offset zero. The 304-CU MI300X fixture uses WGM1/XCC1 and zero stagger, with launch words `0x00000001` and `0x4c010001`. Per row and LTO build, packed and external replay verify 99,588 D cells and 86,988 untouched slots for 64×32, or 99,076 D cells and 95,948 untouched slots for 32×64. Both routes detect shifted A and missing bias in the second record. The fixture covers zero K and alpha, complete blocks and tails, padded M/N edges, sparse records, mixed epilogues and a short physical launch.

Use `TILE=64x32` or `TILE=32x64`, `FORMAT=hhs` or `FORMAT=bbs`, and the source index from the table.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --solution-index "$INDEX" \
  --launch-abi standalone-v3 --output selected.s
"$GENERATOR" --emit-config "k1-${TILE}-mfma16-${FORMAT}-k-n-depth128" \
  --target gfx942 --output named.s
cmp selected.s named.s
```

Run each original and generated image through the matching replay mode with its own symbol.

```sh
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-k-n-64x32 "$FORMAT" 128
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-k-n-32x64 "$FORMAT"
```
