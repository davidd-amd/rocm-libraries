# gfx950 Stream-K whole tiles from an XCD queue

The pinned writer and the standalone LLVM generator completed the same three whole-tile workloads in CPU replay. Each ran two consecutive launches with the same queues. Every launch reset all eight counters, reproduced the CPU GEMM output and preserved output padding and partial workspace. Physical GPU performance and forward progress across XCDs still need measurement.

## Launch and scheduling

The reference is gfx950 HSS Origami solution 31 from ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. Its linked writer artifact has SHA-256 `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. It uses the same 216-byte version-3 metadata and 41 argument records as the static writer. The dynamic mode bit changes how the six words beginning at byte 72 are interpreted.

| Byte offset | Dynamic value |
| --- | --- |
| 72 | `ItersPerTile`, ceiling of K divided by DepthU 32 |
| 76 | `TotalItems`, the batch-inclusive tile count |
| 80 | `SKTiles = 0` combined with mode bit 30 |
| 84 | `SKSplit`, min(2, `ItersPerTile`) |
| 88 | `SKItersPerWI`, floor of `ItersPerTile` divided by `SKSplit` |
| 92 | `SKGrid`, the number of launched workgroups |

The four header words are `{1, 0, 0x2000, SKGrid}`. This selects the original eight-XCD mapping with zero WGM, chunk size, and split-K remap fields. The pinned host's dynamic setting can force the hybrid mode, and its mapping settings can supply those values. The standalone profile accepts eight or more workgroups, no more workgroups than items, positive K, and a non-null, 128-byte-aligned `AddressFlags` at byte 64. The optional partial workspace pointer at byte 104 remains unused for these whole-tile launches.

Workgroup rank before the writer's XCD remap determines queue `q = rank % 8`. Each queue has one 32-bit counter at `AddressFlags + 128*q`. At launch the caller sets all eight counters to zero. The first 1,024 bytes contain counters and padding. Partial-ready flags start at byte 1,024.

A workgroup claims a ticket with one wrapping atomic increment and broadcasts it through a four-byte LDS mailbox. If there are T whole tiles and G workgroups, define `share(total,q) = floor(total/8) + (q < total%8)`. The wrap threshold is `share(T,q) + share(G,q) - 1`. Each assigned workgroup takes one extra ticket to exit, so every queue records exactly enough increments to return to zero. The kernel exits on `8*ticket + q >= T`. With G < T, that interleaved index selects the tile. With G = T, the writer uses `q*floor(T/8) + min(q,T%8) + ticket` to give each XCD consecutive tiles.

The LLVM profile reuses the ordinary traversal, LDS staging, MFMA accumulation and output. It replaces the writer's scalar counter instruction and explicit wave-wide mailbox with LLVM's `atomicrmw uinc_wrap`, a single work-item doing the claim, and an LDS rendezvous. The assembler shows one returning global atomic increment and one five-fragment MFMA body. The profile is selected with `--emit-config k0-160x32-sk5-dynamic --target gfx950`.

## Checks

| Workload | Work items / workgroups | Exact output cells per dispatch |
| --- | ---: | ---: |
| 640×64×64 | 8 / 8 | 40,960 |
| 641×33×65, M/N edge and K tail | 10 / 10 | 21,153 |
| 641×63×97, two batches, beta active | 20 / 9 | 80,766 |

The original writer and both LLVM LTO modes pass all three workloads. The second dispatch resets D but reuses the same counter allocation without a host reset. Tests check every output value, D padding, each of the eight counters, counter padding, the following flag line and partial workspace. A host-side probe compiles the pinned `Dynamic::computeSplit` body and emits the exact six words for each workload.

Six rejected packets preserve D, workspace and the counter region. The cases cover mixed tiles, all-partial tiles, a clear dynamic mode bit, four XCDs, null counters, and fewer workgroups than queues. Both LTO builds pass linked and relocatable launch ABI and repeatability checks. All three pre-existing Stream-K profiles, plus nine ordinary, preshuffled and FP8 profiles, keep their exact assembly bytes in both builds.

The generated profile uses 29,572 LDS bytes and zero private-segment bytes. The descriptor reports next-free VGPR counts of 240 without LTO and 244 with LTO, compared with 84 in the original writer. Device occupancy, physical cache behavior and throughput remain measurement questions. Dynamic partials, neighbor stealing, prefetch across persistent iterations and other hardware partitions are outside this profile.

Run the assembly, ABI and bounds-checked replay with `ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k' --output-on-failure` in each LTO configuration. [Integrated artifact and replay hashes](dynamic-stream-k-and-gfx90a-k1.tsv)
