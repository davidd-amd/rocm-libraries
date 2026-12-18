# gfx950 K0 overlaps direct LDS copies with MFMA

**Bottom line.** The opt-in interleaved schedule lets two MFMA instructions run while the next A and B tiles are still being copied into LDS. In the aligned test with transposing B reads and PGR1, the two schedules executed the same number of wave instructions. GPU timing is needed to measure the effect of moving the wait.

| 64×64 aligned, LLVM O2, LTO off | PGR | Direct LDS | Interleaved LDS | Change |
|---|---:|---:|---:|---:|
| Scalar B reads | 1 | 16,584 | 16,304 | −1.7% |
| Transposing B reads | 1 | 14,120 | 14,120 | 0% |
| Scalar B reads | 2 | 16,072 | 15,792 | −1.7% |
| Transposing B reads | 2 | 14,616 | 14,672 | +0.4% |

The table counts wave instructions reported by rocJitsu for 64×128×224. The direct schedule issues the next global-to-LDS copies before loading the current bank's MFMA operands. The interleaved schedule reads those operands first, then issues the future copies into their own bank. LLVM still selects instructions, assigns registers and inserts waits. In the pinned O2 build with transposing B reads, the first two of four MFMAs run before the full VMEM wait for the future copies.

All 16 interleaved images passed the extended rocJitsu CPU GEMM and padding checks under LLVM 22, with O1 and O2, both device LTO settings, and PGR1 and PGR2. The wait checker reported zero hazards for those 16 linked images. The launch ABI and LDS size match the direct schedule. The linked IR model independently checks the number of direct copies made on a fully aligned problem and compares both split-K workspace schedules to CPU GEMM.

[128 verified profile dispatches](model-counts.tsv)

To compare on a gfx950 GPU, first build both schedules with the same flags. Then use one manifest for the existing correctness and paired hardware timing commands. PGR0 uses `direct128` and has no future tile to interleave. [Hardware commands](../../README.md)

```sh
python3 -B bench/gfx90a.py build --target gfx950 --include-multifragment \
  --staging wide --lds-b-read transpose --lds-copy direct128 --lds-copy interleaved128 \
  --prefetch 1 --prefetch 2 --output "$run_dir/gfx950-interleaved"
```
