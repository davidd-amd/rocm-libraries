# gfx950 K0 keeps direct LDS copies for full blocks before a K tail

**Bottom line.** With aligned A and B, a partial K block previously sent the whole GEMM through scalar staging. The separate-tail option retains direct LDS transfers for complete 32-element K blocks and uses masked scalar staging for the final block. On 256×256×225, the 64×64 PGR1 image executed 43% fewer wave instructions in rocJitsu. Physical timing is pending.

| Aligned K tail, PGR1, O2, LTO off | Direct LDS with whole-K guard | Direct LDS with separate tail | Change |
|---|---:|---:|---:|
| 64×64 | 231,200 | 132,816 | −42.6% |
| 128×128 | 135,376 | 92,392 | −31.8% |
| 256×128 | 106,600 | 78,164 | −26.7% |
| 256×256 | 98,856 | 75,348 | −23.8% |

All rows count wave instructions for the same 2,048 MFMA operations. The 64×64 image also reduced LDS instructions from 11,264 to 4,096. The test aligns A's leading dimension to 232 FP16 elements so that every complete 16-byte transfer can use the direct path. Odd strides and partial M/N tiles still use the existing scalar fallback.

The new flag combination was checked on all four tile shapes and all three prefetch depths. The linked CPU model proves that the aligned 225-element case copies both operands directly for its seven full blocks, then checks the final output and the two split-K workspace plane layouts against CPU results. Linked rocJitsu images also matched CPU GEMM and padding, and the static wait checker reported zero hazards for the twelve direct-tail images. All 24 additional register, direct and interleaved images at 64×64 and 128×128 passed raw replay and wait checks with device LTO on and off.

[Aligned K-tail counts](aligned-tail.tsv) · [Full-K and fallback counts](control-and-fallback.tsv)

Add `--lds-tail separate` to the [large-tile sweep](../gfx950-k0-large-tiles-20261217/README.md). Select `run --case aligned-k-tail` to use K=1025 and an A stride of 1032 FP16 elements. The runner verifies that case against CPU GEMM and hipBLASLt before timing.
