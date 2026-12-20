# Verified the last ten gfx942 rows in the two-fragment screen

The pinned sample grows from 454 to 464 accepted rows. Two entries use existing 16×128 HHS K/N configurations. The other eight add configuration values for the existing grouped launch, MFMA and LDS builders. All ten rows match their original writer in packed and external CPU replay with device LTO on and off. [Native and LLVM artifacts](gfx942-k1-bounded-fragments-native.tsv)

| Tile | Layout | Precision | DepthU32 | DepthU64 | DepthU128 |
| --- | --- | --- | --- | --- | --- |
| 16×128 | K/N | HHS and HSS | 125 | 295 | |
| 16×128 | K/K | HHS and HSS | 119 | 281 | |
| 64×32 | K/K | HHS | | | 803 |
| 64×32 | K/K | BBS | | | 359 |

The pinned source files are the grouped `Alik_Bjlk` and `Alik_Bljk` FreeSize catalogs for HHS, HSS and BBS under `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Native captures use writer `72b46468583fbf282b8b207e756133547aefc3ad`. The selector checks each exact UID, source A/B read widths, source LDS bank mode, register mode, mapping and raw accumulation field. The 16×128 entries use raw null accumulation. The two 64×32 entries specify MultipleBuffer and launch with single-split output.

The 144-byte v3 packet matches all 29 fields. Both images preload 11 words at offset zero. Both LTO builds use Clang 20.1.2 and ROCm 7.2.4 AMD LLVM 22. The fixture uses WGM1/XCC1, zero stagger and a 304-CU MI300X host, with launch words `0x00000001` and `0x4c010001`. Each 16×128 row and LTO mode checks 100,278 D values and 113,562 untouched slots. Each 64×32 pair checks 99,588 D values and 86,988 untouched slots. Both routes detect a shifted A pointer and missing bias in the second record. Physical GPU timing remains unmeasured.

## Remaining rows

All 34 rows in the original two-fragment geometry screen now have pinned proofs. The full sample still has 16,195 rejected rows. The 2,006 rejects that pass the same K/N or K/K, HHS/HSS/BBS, scalar-output, offline launch and split-one source screen break down as follows.

| First geometry boundary | Rows |
| --- | ---: |
| More than four fragments on one axis | 1,234 |
| Different MFMA form or wave size | 360 |
| Two padded LDS banks exceed 64 KiB | 288 |
| Fit the current four-fragment and two-bank calculation | 124 |

Of the 124 that fit, 104 have a three-fragment axis and 20 have a four-fragment axis. The next concrete reuse check is to prove three and four fragments per wave axis through the shared geometry and lane mapping. The strongest single group is ten 16×256 DepthU32 K/N MultipleBuffer rows with a `[1,4]` fragment grid and 256 threads. Two raw-null controls share that geometry. Start with HHS 1665 and BBS 1221, which have the same read widths and no non-temporal override. The two-bank calculation gives 54,400 bytes before any native proof. A one-bank staging policy could separately fit 220 of the 288 memory-limited rows by size, with its own synchronization and native evidence.

## Reproduce a row

Set `TILE`, `FORMAT`, `DEPTH`, `AXES` and `INDEX` from the table. Set `B_AXIS` to `n` for `AXES=kn` or `k` for `AXES=kk`.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --solution-index "$INDEX" \
  --launch-abi standalone-v3 --output selected.s
"$GENERATOR" --emit-config "k1-${TILE}-mfma16-${FORMAT}-k-${B_AXIS}-depth${DEPTH}" \
  --target gfx942 --output named.s
cmp selected.s named.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-fragmented "$TILE" "$FORMAT" "$AXES" "$DEPTH"
```
