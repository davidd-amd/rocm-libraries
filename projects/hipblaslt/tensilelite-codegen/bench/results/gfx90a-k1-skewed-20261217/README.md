# Nine-record K1 holdout on gfx90a

The packed and external routes each passed all nine records and 116
workgroups on a local MI210. Both LLVM images and the repeated LTO-off
image matched CPU GEMM and output-padding sentinels before and after
timing. The image matrix came from `4e69fc6f40d`, and the runner came from
`9ed328ad42c`. Both were built in the
`tensilelite-gfx90a:llvm22-rocm10.2` container.
[Image manifest](manifest.json)

Ten warmups preceded 101 rounds of single-dispatch HIP event timing for
each route. The third launch position was about 25 µs slower across the
three arms, so the middle half of the same-round changes spans roughly
−14% to +15% for the identical image. Matching by launch position across
each complete three-round rotation gives 99 comparisons per route.

| Route | LTO off median GPU µs | LTO on median GPU µs | LTO on change, median (p25–p75) | Identical-image change, median (p25–p75) |
| --- | ---: | ---: | ---: | ---: |
| Packed | 153.44 | 154.72 | +0.63% (−0.38% to +1.91%) | −0.81% (−1.79% to +0.34%) |
| External | 154.88 | 156.64 | +1.04% (−0.30% to +2.39%) | 0.00% (−1.13% to +1.10%) |

The timing differences are small relative to the control intervals.
This run establishes correctness for the holdout and leaves the runtime
effect of LTO unresolved. The CPU-only run uses no library timing arm.
[Position-matched timings](position-matched.tsv)

Alola job `68902313` repeated the checks on another MI210 with ROCm
7.2.4, using the same images and runner revision. All nine records
passed through each route. The position-matched medians for LTO
were +0.78% on packed records and +0.75% on external records. The
identical-image medians were −1.53% and +0.77%, respectively. Both
LTO intervals span zero across the middle half of results.
[Alola position-matched timings](position-matched-alola.tsv)
