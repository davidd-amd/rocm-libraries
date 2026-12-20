# Remaining gfx942 grouped WGM1 SourceSwap rows

This follow-up uses the existing full-packet A-M/B-K LLVM bodies. It follows the isolated four-row WGM1 patch and three-row WGM8/stagger patch. It extends the exact source UID table using the previously verified SourceSwap and raw accumulation checks.

## Source classes

The pinned files are `aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. This cohort uses A contiguous along M, B contiguous along K, FP16 A/B, FP32 accumulation, five existing macro tiles, wave64, 16×16×16 MFMA, DepthU32/64/128, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger and scalar output. HSS uses FP32 C/D. HHS uses FP16 C/D.

The source census starts with 96 rows across these tile and depth families. The earlier patches cover the 42 unswapped rows, four swapped WGM1 rows and three WGM8/stagger rows. The remaining 47 are WGM1 with SourceSwap=true.

SourceSwap reverses native MFMA A/B inputs and changes the LDS and accumulator-to-output lane mappings. It keeps the in-memory A-M/B-K layout and the 29-field, 144-byte launch packet. MIArchVgpr and NonTemporalB change the native register and memory instructions. The MultipleBuffer source rows retain GSU1, so the pinned host uses the direct grouped kernel on both routes.

## Verification method

Capture each original with writer `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Compare the complete launch metadata to the matching existing LLVM program built with the pinned Clang 20.1.2 and ROCm 7.2.4 SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Reuse the prior linked LLVM programs for CPU replay in both LTO modes.

Replay each original and both LLVM images using the asymmetric fixture from the SourceSwap scout. It varies M, N, operand strides, operand values, alpha, beta and K tails. Both packed and external routes check mixed bias, scale and activation, D padding, argument record guards and a deliberately shifted second A pointer.

Generate only the source aliases that pass. Verify the complete pinned census, exact matches against the existing LLVM assembly for each new row, repeatability and compact-packet refusal. Compare every previously admitted row in each LTO build against its saved assembly hash.

## Results

| Native source contract | Verified rows | Held rows |
| --- | ---: | ---: |
| Standard, raw accumulation absent | 40 | 0 |
| MultipleBuffer, MIArchVgpr, NonTemporalB=0 | 5 | 0 |
| MultipleBuffer, MIArchVgpr, NonTemporalB=4 | 2 | 0 |

All 47 verified originals match the exact launch metadata and CPU outputs on both routes with both LLVM builds. Each build's replay checks 349,976 D values and preserves 108,732 padding slots across the cohort. Every original and generated kernel passed with ordinary allocation bounds.

The exact full-corpus admission count grows from 218 to 265 in each LTO build. Each of the 94 added row/LTO pairs emits the existing typed kernel byte for byte, repeats identically, and rejects the compact packet. All 436 earlier row/LTO assembly hashes and prior inspection records are preserved. The 47 admitted rows reuse existing linked programs. GPU correctness and timing are pending. [Per-row ABI, replay and hash receipts](gfx942-k1-source-swap-rest.tsv) [Complete verified source scope](gfx942-k1-source-swap-verified-scope.tsv)

All 96 rows in the screened A-M/B-K source cohort now have CPU verification. They share 30 configurations per LTO build.

## Reproduce HHS row 1811

Use either LTO build, the pinned HHS catalog and the shared SourceSwap replay mode.

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index 1811
"$GENERATOR" --emit-config k1-16x64-mfma16-hhs-a-m-b-k --target gfx942 \
  --output existing.s --depth-u 128
cmp selected.s existing.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj selected.s -o selected.o
"$LLVM_BIN/ld.lld" -shared --no-undefined selected.o -o selected.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' selected.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" selected.hsaco \
  "$symbol" --gfx942-k1-source-swap f16 128 16x64
```
