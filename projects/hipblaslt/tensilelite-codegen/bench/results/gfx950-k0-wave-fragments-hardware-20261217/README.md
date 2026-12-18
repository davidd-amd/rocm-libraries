# gfx950 K0 wave fragments on MI355X

The **64×64 tile with prefetch 1** took **321.96 µs** on 4096³.
That is 30.52% less GPU time than the 32×64 transposing-read kernel
at the same prefetch depth and 50.92% less than the 512-thread
32×64 control. It took 2.99× as much GPU time as the explicit
hipBLASLt 256×256 solution (`63943`, 108.04 µs) by paired median.

## Correctness and timing

Alola job `68902761` used the ROCm 7.14.0 and AMD LLVM 23.0.0git
container from the [LDS comparison](../gfx950-k0-lds-hardware-20261217/README.md).
The generator and runner came from `0c15410b62b0d076def32ea032199fb9b1e2a3da`.
The 512-thread control and prefetch-2 32×64 transpose image reproduced
their previous code objects byte for byte. Each of ten LLVM images
passed all 15 workloads against CPU GEMM and hipBLASLt, including D
padding, in both verification runs. The timed arms used 31 paired
rounds after ten warmups, with two launches per sample for `large`
and 32 for `k-tail`. The library's heuristic selected algorithm
`62155` (32×32). The explicit run selected `63943` for `large`.
[Image manifest](manifest.json)

All three tiles in the table use 256 threads, MFMA K=32, eight-byte
B padding, transposing B reads and device LTO off. Times are median
GPU microseconds per launch.

| LLVM tile | Large p0 | Large p1 | Large p2 | K tail p0 | K tail p1 | K tail p2 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 32×64 | 468.20 | 463.18 | 539.56 | 33.87 | 31.90 | 33.42 |
| 64×32 | 474.48 | 475.32 | 530.70 | 30.52 | 29.22 | 30.48 |
| 64×64 | 358.12 | 321.96 | 325.56 | 35.51 | 34.31 | 35.74 |

The middle half of the 64×64 versus 32×64 prefetch-1 pair on
`large` was −30.67% to −30.07%. The duplicate 512-thread control
ranged from −0.71% to +0.55%. The best larger tile on `k-tail` was
64×32 with prefetch 1, at 29.22 µs versus hipBLASLt's 20.50 µs.
This tile sweep used the existing scalar fallback for short K.
[Paired timing data](comparison.tsv)

## Hardware counters

Each profiling pass repeated the 4096³ correctness check. The
matched prefetch-1 tiles retain the same MFMA count as hipBLASLt.
Moving to 64×64 halves the wave count and reduces LDS instructions
by one third compared with 32×64, while using 24 additional
profiler-reported VGPRs per thread.

| 4096³ profile | Waves | LDS instructions | Video memory fetched, MiB | VGPRs reported by rocprofv3 |
| --- | ---: | ---: | ---: | ---: |
| LLVM 32×64, prefetch 1 | 32,768 | 37,748,736 | 922.28 | 88 |
| LLVM 64×64, prefetch 1 | 16,384 | 25,165,824 | 556.91 | 112 |
| hipBLASLt 256×256 | 1,024 | 3,164,160 | 198.16 | 128 |

The 64×64 tile still issues about eight times as many LDS
instructions and fetches about 2.8 times as much video memory as
the library kernel.
[Hardware counters](counters.tsv) · [Dispatch metadata](dispatches.tsv)
