# gfx950 K0 LDS padding, tail staging and transposing reads on MI355X

Transposing B reads took **540.66 µs** on 4096³, 17.99% less GPU
time than the 512-thread LLVM 32×64 control. The best LLVM arm took
5.04× as much GPU time as hipBLASLt's explicit 256×256 solution
(`63943`, 107.32 µs) by paired median.

On the 1024×1024×1025 K-tail workload, staging the partial block
after the wide-load queue drained took **22.19 µs**. That was 40.06%
less time than the corresponding 8-byte-padding control and 9.48%
more than hipBLASLt's heuristic 32×32 solution (`62155`, 20.26 µs).

## Correctness and timing

Alola job `68902735` verified ten LLVM images against CPU GEMM and
hipBLASLt on each of the 15 workloads, including D padding. The
heuristic and explicit-large runs each completed verification. All
images used prefetch 2 and device LTO off. Both runs recorded 31 paired
rounds after ten warmups. The hipBLASLt version was `100400`, revision
`9811f2ea`. Algorithm `63943` was requested only for `large`. The
other cases used heuristic algorithm `62155`.

The generator and runner came from `43a5d5da2f1ec5004dd9f456f6262c3cafc4966e`.
The Alola image supplied ROCm 7.14.0 and AMD LLVM 23.0.0git
(`52226beb`, patch `440716f8`). The job resolved two malformed
`llvm-config --system-libs` flags to the image's exact bundled zlib
and zstd files. The earlier comparison's control images were built
with LLVM 22 and have different hashes. The table uses pairs from
the same LLVM 23 run.
[Image manifest](manifest.json)

| Direct paired comparison | Large, explicit 63943 | Aligned, heuristic | K tail, heuristic | N edge, heuristic |
| --- | ---: | ---: | ---: | ---: |
| 8-byte vs 32-byte B padding | −13.97% | −6.80% | −2.48% | −4.54% |
| Guarded staging vs 8-byte control | +11.24% | +12.71% | −34.06% | +4.79% |
| Separate tail vs 8-byte control | +1.16% | +1.41% | −40.06% | +2.79% |
| Transposing B reads vs 8-byte scalar B reads | −14.56% | −20.00% | −10.67% | −12.97% |

Each row holds the 256-thread 32×64 tile and MFMA K=32 fixed. The
duplicate 512-thread control's middle half ranged from −0.93% to
+0.36% on the explicit-large run and from −0.40% to +0.47% on K
tail. The transpose and separate-tail variants were timed
independently.
[Paired timing data](comparison.tsv)

## Hardware counters

All profiling passes repeated exact output and padding verification.
The table reports the profiler's `SQ_LDS_BANK_CONFLICT` cycles,
`SQ_INSTS_LDS` instructions, and `FETCH_SIZE` converted to MiB on
4096³. All entries except the 512-thread control and hipBLASLt use the
256-thread 32×64 tile with MFMA K=32.

| Profile | LDS bank-conflict cycles | LDS instructions | Video memory fetched, MiB | VGPRs reported by rocprofv3 |
| --- | ---: | ---: | ---: | ---: |
| LLVM 32×64, 512 threads | 33,554,432 | 100,663,296 | 1,149.84 | 64 |
| 32-byte B padding | 134,217,728 | 88,080,384 | 1,168.71 | 124 |
| 8-byte B padding | 0 | 88,080,384 | 1,147.98 | 124 |
| 8-byte B padding, transposing B reads | 33,554,432 | 37,748,736 | 702.27 | 100 |
| hipBLASLt 256×256 | 65,536 | 3,164,160 | 198.16 | 128 |

Eight-byte padding eliminated measured bank-conflict cycles with
scalar B reads on both profiled workloads. Transposing B reads
introduced some conflicts while removing 57% of LDS instructions and
24 profiler-reported VGPRs on 4096³. The transpose issued 8.39M MFMA
instructions, equal to the library kernel, with 32,768 waves and
37.75M LDS instructions versus 1,024 waves and 3.16M LDS instructions
for the library.
[Hardware counters](counters.tsv) · [Dispatch metadata](dispatches.tsv)
