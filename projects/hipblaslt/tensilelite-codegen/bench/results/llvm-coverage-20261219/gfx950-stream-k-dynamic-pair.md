# gfx950 Stream-K dynamic two-way partial reduction

The pinned writer and both LLVM LTO builds pass the same three CPU replay fixtures for one 160×32 output tile. Each fixture checks all 5,120 output cells, both FP32 workspace slots, the queue padding, and the reset of the work queues and the tile's arrival counter. The cancellation fixture distinguishes an ordered sum of two FP32 partials from a single K loop. Beta is 2 and alpha is 0.5 throughout.

## Exact launch

The base is the linked gfx950 HSS Origami writer for solution 31 at ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. Its SHA-256 is `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. The version-3 packet still has 41 arguments in 216 bytes. Its header is `{1, 0, 0x2000, 2}`. The six hybrid words at byte 72 are `{4, 2, 0x40000001, 2, 2, 2}`. They specify four K blocks, two work items, one split tile in hybrid mode, two parts, two blocks per part, and two workgroups.

The pinned host `Dynamic::computeSplit` produces these values with one tile, four iterations, a static grid of two and space for two partials. The host accepts two workgroups for eight XCD queues because only queues 0 and 1 have work items. Each group's first queue ticket selects one partial. Its next ticket terminates that queue and wraps the counter back to zero.

| Relative address | Contents |
| --- | --- |
| `AddressFlags + 128*q` for q=0 through 7 | Eight queue counters, initialized to zero |
| `AddressFlags + 1024` | Tile 0 arrival counter, initialized to zero |
| `AddressWS` | The first 5,120 FP32 values from K in [0, 64) |
| `AddressWS + 20,480` | The second 5,120 FP32 values from K in [64, 128) |

Both partials use the same interleaved writer workspace layout as the static pair. Each claimant releases its local workspace stores before passing the workgroup barrier. One lane increments the tile arrival counter using an agent-scope acquire-release atomic and broadcasts the old value through the queue's existing LDS mailbox. The first arrival takes its end-of-queue ticket. The second arrival acquires the peer's writes, adds that peer to the workgroup's local accumulator, and calls the ordinary output builder once. The wrapping arrival atomic resets the count to zero. Neither claimant needs to poll the other.

## Evidence

- The standalone generator shares the dynamic queue dispatcher, workspace mapping, traversal, split plan, LDS staging, matrix reduction and output builders. The added path is the bounded packet guard and arrival-based fold. Select it with `--emit-config k0-160x32-sk5-dynamic-pair --target gfx950`.
- Exact output/workspace replay matches the reference for an integer fixture, a coordinate-indexed fixture and a cancellation fixture. Four rejected packets preserve all buffers. They clear the hybrid mode bit, give the wrong partial length, omit counters, or omit workspace.
- Both LTO configurations pass ELF/assembly repeatability and the linked/relocatable 216-byte ABI checks. Previous static, persistent, tree-pair, dynamic whole-tile and nine representative ordinary/preshuffled/FP8 profiles compare byte-for-byte in both configurations.
- The generated assembly uses two returning wrapping atomics and agent-scope cache writeback/invalidate around arrival. It uses 29,572 bytes of LDS and zero private bytes, with next-free VGPR values of 280 without LTO and 322 with LTO. These values describe code objects, while physical occupancy and throughput remain unmeasured.

The experiment covers one tile, K=128, two equal parts, 256-thread workgroups, no work stealing and the eight-XCD topology. CPU replay provides functional evidence. Physical cache ordering and scheduling across XCDs, other arrival orders, arbitrary split counts and mixed whole/partial scheduling need separate evidence.

Run the assembly, ABI and bounds-checked replay with `ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k' --output-on-failure` in each LTO configuration. [Integrated artifact and replay hashes](dynamic-stream-k-and-gfx90a-k1.tsv)
