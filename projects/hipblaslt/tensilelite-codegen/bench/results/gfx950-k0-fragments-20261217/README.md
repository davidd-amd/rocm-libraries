# gfx950 K0 shared-A fragments and wider MFMA on MI355X

The 512-thread 32×64 kernel was the fastest LLVM image on both timed
workloads. Assigning two output fragments per wave to halve the wave
count increased 4096³ GPU time by 6.04%. Switching that 256-thread kernel
from MFMA K=16 to K=32 halved the MFMA instruction count and added a
further 6.99% by direct paired comparison.

## Correctness and timing

Alola job `68902555` used an AMD Instinct MI355X. The generator and
benchmark runner came from `2feea70f8c4f7adc78a7abb2e0dc4f3e7ea31133`.
All LLVM images used wide staging, prefetch 2, and device LTO off.
The 32×32 and 512-thread 32×64 images match the earlier comparison
byte for byte. Each of the four images passed all 15 workloads against
CPU GEMM and the installed hipBLASLt, including D padding. Both library
selections completed verification. The explicit selection applies to
`large`. The other workloads used the heuristic.
[Image manifest](manifest.json) · [Earlier comparison](../gfx950-k0-32x64-confirm-20261217/README.md)

Each comparison used 31 paired rounds after ten warmups, with batched
stream events and a duplicate of the 512-thread LLVM image. Percentages in the table compare median GPU time with the selected hipBLASLt solution. hipBLASLt version `100400`,
revision `9811f2ea`, selected algorithm `62155` (32×32) by heuristic
and algorithm `63943` (256×256) when explicitly requested.

| Workload | hipBLASLt algorithm | Launches per sample | LLVM 32×32 vs hipBLASLt | LLVM 32×64, 512 threads vs hipBLASLt | LLVM 32×64, 256 threads, K=16 vs hipBLASLt | LLVM 32×64, 256 threads, K=32 vs hipBLASLt |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Large | 62155 | 2 | −14.23% | −17.77% | −12.57% | −6.13% |
| Large | 63943 | 2 | +573.21% | +547.21% | +586.52% | +635.19% |
| K tail | 62155 | 32 | +71.97% | +64.92% | +97.80% | +93.10% |

For `large` with explicit algorithm `63943`, the middle half of
paired changes was +5.42% to +6.70% for 256 versus 512 threads at
MFMA K=16 and +6.55% to +7.58% for MFMA K=32 versus K=16 at 256
threads. The duplicate 512-thread image ranged from −0.62% to +0.42%.
Against the library kernel, the 512-thread image took 6.50× as much
GPU time by paired median. With heuristic algorithm `62155`, the
256-thread K=32 kernel improved `k-tail` 2.43% over its K=16
counterpart and remained 16.92% slower than the 512-thread image.
[Paired timing data](comparison.tsv)

## Hardware counters

Each counter pass verified all four LLVM images against CPU GEMM and
algorithm `63943`. The trace distinguished the two 256-thread images
by their runner dispatch order, with matching grid and workgroup
dimensions. The counter receipt reports relative changes in memory fetches.

| Per 4096³ GEMM | LLVM 32×32 | LLVM 32×64, 512 threads | LLVM 32×64, 256 threads, K=16 | LLVM 32×64, 256 threads, K=32 | hipBLASLt 63943 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Waves | 65,536 | 65,536 | 32,768 | 32,768 | 1,024 |
| MFMA instructions | 16,777,216 | 16,777,216 | 16,777,216 | 8,388,608 | 8,388,608 |
| LDS instructions | 100,663,296 | 100,663,296 | 92,274,688 | 88,080,384 | 3,164,160 |

The narrower workgroup leaves video memory traffic close to the
512-thread control and raises VGPR use. The wider MFMA reaches the
library's MFMA instruction count while issuing about 28× as many LDS
instructions and fetching about 6× as much video memory. These
counters identify differences to investigate. Next, compare 8-byte
and 32-byte B padding on hardware with the same 256-thread K=32
geometry. Compare both short-K staging strategies against the
8-byte control separately.
[Hardware counter values and dispatch metadata](counters.tsv)
