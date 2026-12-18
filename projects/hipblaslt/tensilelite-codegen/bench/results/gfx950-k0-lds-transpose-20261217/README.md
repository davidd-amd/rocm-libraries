# gfx950 K0 transposing LDS reads

**Two transposing LDS reads replace eight scalar reads for each B
fragment.** On the aligned rocJitsu workload, the kernel executes 57%
fewer LDS instructions and uses 16 fewer vector registers per thread.
Both images match CPU GEMM. On MI355X, transpose reduced 4096³ GPU
time by 14.56% against 8-byte padding with scalar B reads.
[MI355X timings and counters](../gfx950-k0-lds-hardware-20261217/README.md)

| 32×64 K0, 256 threads, MFMA32, 8-byte B padding | Scalar B LDS reads | Transposing B LDS reads |
| --- | ---: | ---: |
| Wave instructions | 32,240 | 26,224 |
| LDS instructions | 2,352 | 1,008 |
| Modelled LDS cycles | 5,824 | 4,032 |
| VGPRs per thread, LTO off | 124 | 108 |
| LDS allocation | 14,592 B | 14,592 B |

This is the 64×128×224 aligned problem with LTO off. Both images
execute 224 MFMA instructions. The transpose introduces 896 modelled
conflict cycles with 8-byte B padding and lowers total modelled LDS
cycles. No B padding reduces the register count to 104 and increases
the modelled LDS cycles to 5,824. The branch exposes these settings
for hardware measurement. Moving the gap to each 128-byte B row
also left 896 modelled conflict cycles with 8 bytes of padding.

The builder still writes B's row-major tile to LDS. Each group of
16 lanes issues wide reads from four successive K rows. LLVM's
`llvm.amdgcn.ds.read.tr16.b64.v4f16` intrinsic returns four K
values for one destination column. Combining two such loads gives
MFMA the eight FP16 B values it expects per lane. LLVM selects the
instruction, schedules it, allocates registers and inserts waits.
[AMDGPU selection pattern](https://github.com/llvm/llvm-project/blob/main/llvm/lib/Target/AMDGPU/DSInstructions.td)

## Checks

- The 58 images cover the original geometries, 13 padding choices
  and both LTO settings. All preserve the 176-byte K0 launch
  arguments and reproduce their assembly, object and linked image.
- The [raw rocJitsu summary](rocjitsu-profiles.tsv) contains 232
  complete dispatches with CPU GEMM and output padding checked.
  All 26 transpose images also passed nine extended GEMM cases
  and the static wait checker.
- Shifting each transpose read by eight LDS bytes produced a
  wrong first output value and the GEMM comparison rejected it.
- The linked-IR CPU replay covers direct output and both split-K
  workspace schedules. The 32 earlier padding profiles reproduce
  byte for byte. Correcting the IR alignment of A's 4-byte loads
  also left all 18 prior K-tail comparison images unchanged.

[Build and verify the transposing B profiles](../../README.md#compare-gfx950-k0-transposing-lds-reads)
