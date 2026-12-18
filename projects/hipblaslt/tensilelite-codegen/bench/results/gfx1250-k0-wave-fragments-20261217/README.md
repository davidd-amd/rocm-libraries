# gfx1250 K0 shares B across two WMMA row fragments

**Bottom line.** The 64×32 tile uses both of each wave's A fragments with one B fragment. On the aligned 256×256×224 fixture, it used 32% fewer wave instructions than 32×32 with the same LDS transpose and PGR1. It also used 25 more VGPRs. Physical GPU timing is pending.

| LDS transpose, PGR1, LLVM O2, LTO off | 32×32 | 64×32 |
|---|---:|---:|
| Workgroups for 256×256×224 | 64 | 32 |
| Wave instructions | 297,216 | 201,728 |
| Global-memory instructions | 9,216 | 7,424 |
| LDS instructions | 5,376 | 2,688 |
| WMMA instructions | 1,792 | 1,792 |
| VGPRs | 73 | 98 |

Both builds use four wave32 waves per workgroup, 2 KiB of LDS with this staging mode and the same 176-byte launch argument layout. The app chooses two row fragments. The shared LLVM builders load distinct A operands and reuse B. The partial-wait checks show both WMMAs consume those values before the wait for the next group.

The aligned savings did not carry over uniformly to the edges. For 129×64×224, the larger tile executed 336 WMMA instructions, compared with 280 for 32×32. Total instructions were 52,972 and 55,128 respectively.

## Verification

- All 16 linked 64×32 images passed eight CPU GEMM cases in rocJitsu, including K tails, odd strides, alpha zero, beta-active edges and separate batch pointers. The matrix covers scalar staging and all three both-wide B strategies at PGR1 and PGR2 with device LTO on and off.
- The 20-image comparison ran 80 linked profile dispatches. Twelve existing 32×32 profiles match their previous assembly, object and code object byte for byte. Seven focused CTests passed for each LTO setting.
- The static wait checker reported 48 conservative epilogue relative-register reads. Each flagged producer lies outside the eight-register span that the consumer can read. The partial-wait assertions verify the reduction loads and both consumers directly.

[Verified profile counts](model-counts.tsv) · [Hardware benchmark commands](../../README.md)

```sh
python3 -B bench/gfx90a.py build --target gfx1250 --staging wide-lds-transpose \
  --include-gfx1250-wave-fragments --prefetch 1 --prefetch 2 --lto off \
  --output "$run_dir/gfx1250-wave-fragments"
```
