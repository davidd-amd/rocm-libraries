# Branch-built K0 geometries on MI350X

Alola job `68902274` checked the opt-in 32×64 and default 32×32 K0
images from the branch generator. Both used wide A and B loads,
prefetch 2, and device LTO off. The 32×64 image matches the earlier
diagnostic object byte for byte. The generator came from `4e69fc6f40d`,
and the runner came from `9ed328ad42c`.
[Image manifest and generation receipt](manifest.json)

Both images passed all 15 workloads against CPU GEMM and hipBLASLt,
including padding. Each timing comparison used 31 paired rounds after
10 warmups, with a duplicate of the 32×32 image in the same run.
The library version code was `100400`, revision `9811f2ea`.

| hipBLASLt selection | Workload | Launches per sample | 32×32 GPU µs | 32×64 GPU µs | hipBLASLt GPU µs | 32×64 paired change vs 32×32 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Heuristic 62155, 32×32 | Aligned | 64 | 23.82 | 23.64 | 21.90 | −0.75% |
| Heuristic 62155, 32×32 | Short K | 256 | 6.95 | 6.86 | 5.79 | −1.24% |
| Heuristic 62155, 32×32 | K tail | 32 | 39.91 | 38.16 | 23.15 | −4.32% |
| Heuristic 62155, 32×32 | Large | 2 | 808.56 | 796.22 | 950.53 | −2.13% |
| Explicit 63943, 256×256 | Large | 2 | 816.96 | 798.28 | 117.80 | −2.43% |

Against explicit algorithm `63943`, the middle half of the 32×64
paired change was −3.58% to −1.43%. The duplicate 32×32 image ranged
from −0.75% to +0.82% in that comparison. The 32×64 image took 6.73×
as much GPU time as the library's 256×256 image by paired median.
[Paired timing summary](comparison.tsv)

The larger LLVM tile uses 512 threads and 14,976 bytes of LDS per
workgroup. The 32×32 tile uses 256 threads and 12,672 bytes. Their
code-object metadata reports 63 and 72 VGPRs per thread, respectively.
Both launch 65,536 waves for 4096³ with one 16×16 output tile per wave.

## Hardware counter comparison

Alola job `68902317` used a gfx950 MI355X to collect counters for the
same LLVM objects and hipBLASLt algorithm `63943`. The output and
padding matched on each pass. These are single-dispatch counter
collections on MI355X. The paired times above were measured on MI350X.

| Per 4096³ GEMM | LLVM 32×32 | LLVM 32×64 | hipBLASLt 256×256 |
| --- | ---: | ---: | ---: |
| Workgroups | 16,384 | 8,192 | 256 |
| Waves dispatched | 65,536 | 65,536 | 1,024 |
| MFMA instructions | 16,777,216 | 16,777,216 | 8,388,608 |
| LDS instructions | 100,663,296 | 100,663,296 | 3,164,160 |
| Video memory fetched, MiB | 1,547.15 | 1,144.91 | 198.16 |

The 32×64 kernel fetched 26% less from video memory. It halved the
workgroup count by doubling the waves in each workgroup, so its total
wave, MFMA, and LDS instruction counts stayed the same. The library
kernel used 64× fewer waves, roughly 32× fewer LDS instructions, and
half as many MFMA instructions. These counts give several mechanisms
to test, and the comparison varies the tile, staging, and instruction
schedule together.
[Counter values](counters.tsv)

The next controlled experiment is an opt-in 32×64 kernel with 256
threads, assigning two adjacent 16×16 output fragments to each wave.
Keep the existing 512-thread 32×64 image as the control and hold the
K depth and prefetch settings fixed. Check all 15 workloads, then
compare wave count, LDS instructions, video memory fetches, and
paired GPU times on `large` and `k-tail`. Test wider-K MFMA in a
separate change.

The four-image MI355X comparison is complete.
[Shared-A fragments and wider MFMA](../gfx950-k0-fragments-20261217/README.md)
