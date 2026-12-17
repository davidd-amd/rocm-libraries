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
