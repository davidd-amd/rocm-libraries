# gfx950 Stream-K ordered three-part reduction

The pinned catalog writer and both LLVM builds agree on all 42,950 D cells and 128,850 valid workspace values across three launches. The order-sensitive fixtures use FP32 partials L, −L and 1. The writer's `(p0+p1)+p2` gives 1, while `p0+(p1+p2)` gives 0. Beta is active and applied once.

The linked reference is gfx950 HSS Origami solution 31 at ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`, SHA-256 `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. The six hybrid words at byte 72 are `{B, 3*T, 0x40000000|T, 3, floor(B/3), G}`, for B=ceil(K/32), T total tiles and G workgroups. The original host uses this when the static policy chooses three parts per tile and workspace and flag slots fit. The bounded profile requires at least two tiles and at least three K blocks per tile. It uses all eight queue lines and one arrival word per tile, plus `61,440*T` bytes of workspace.

The same dynamic dispatcher and explicit K-range builder feed the existing LDS/MFMA pipeline. The first B mod 3 parts receive one extra block. Each part publishes at workspace slot `3*t+p` using the shared writer layout. The third arrival keeps its local accumulator, reads two peer slots and combines all three parts in index order. The arrival counter wraps to zero, and the existing output builder finishes the tile once.

| M×N×K | Batches | Tile/item/workgroup count | Exact D cells |
| --- | ---: | ---: | ---: |
| 320×32×224 | 1 | 2 / 6 / 6 | 10,240 |
| 321×35×129 | 2 | 12 / 36 / 9 | 22,470 |
| 320×32×65 | 1 | 2 / 6 / 6 | 10,240 |

The CPU trace confirms exactly three arrivals per tile, publication into all workspace slots, and exactly one output-writing workgroup per tile. Across the fixtures, parts 0, 1 and 2 each finish a tile. Enabling LTO changes which part finishes both tiles of the K=224 fixture while preserving the exact result. The queue and arrival counters return to zero.

| Simulated workspace traffic | Original writer | LLVM reloading all slots | LLVM retaining its local part |
| --- | ---: | ---: | ---: |
| Reads for 12 edge tiles | 614,400 B | 645,984 B | 491,520 B |
| Reads for two aligned tiles | 122,880 B | 122,880 B | 81,920 B |
| Writes for 12 edge tiles | 737,280 B | 737,280 B | 737,280 B |

The linked LLVM profile uses 29,572 LDS bytes and zero scratch.
Deliberately reassociating the sum changes the first output from
−5.5 to −6 and fails the cancellation fixture. The traffic counts
come from CPU replay. GPU duration remains unmeasured.

Both LTO builds pass assembly and ELF repeatability, the 216-byte ABI comparison, and numerical replay. Five invalid packets preserve all buffers. All seven earlier Stream-K profiles and nine other profiles retain exact assembly bytes in both modes. The named profile is `k0-160x32-sk5-split3`. The ordinary YAML catalog guard remains in place.
