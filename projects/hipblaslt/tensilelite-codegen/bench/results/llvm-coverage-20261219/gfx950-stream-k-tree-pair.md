# gfx950 Stream-K two-workgroup partial reduction

Both the pinned TensileLite writer and the standalone LLVM generator compute the same 160×32 output tile when two workgroups each process 64 of the 128 K elements. The CPU replay matches every final output and every value in the producer's workspace slot, checks that the owner leaves its own slot untouched, and confirms that the ready flag returns to zero. Both device LTO builds pass the same tests.

## Launch and ownership

The reference is HSS Origami solution 31 from ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. Its linked program is `/tmp/tl-streamk.Np0r2e/original-stream-k-31.hsaco`, SHA-256 `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. The packet is the original version-3, 216-byte layout with 41 argument records. The six schedule words start at byte 72. `AddressFlags` is at byte 64 and `AddressWS` is at byte 104.

For one 160×32 tile and two workgroups, the host's `StreamK::Static::calculateKernelArgs(1, 4, 2, tree, 1, false, false, 1)` calculation gives `{4, 0x40000000, 0, 2, 2, 1}`. The four iterations cover 32 K elements apiece. The header selects one ordinary record and an X grid of two. The four low header dwords are `{1, 0, 0, 2}`. The A and B operands use FP16 and C and D use FP32. The host initializes two 32-bit ready flags to zero and allocates 40,960 bytes of working storage for two FP32 partial slots.

| Workgroup | K interval | Action |
|---|---|---|
| 0 | [0, 64) | Acquires flag 1, loads and adds the peer's partial, clears flag 1 and applies the final output operation. |
| 1 | [64, 128) | Writes its raw FP32 accumulator into workspace starting at byte 20,480, then publishes flag 1. |

For native workitem serial `s`, let `wave = s / 64`, `lane = s % 64`, `f` be one of the five row fragments and `e` one of four per-lane accumulator elements. The native cell is row `16 * (2*f + wave%2) + lane%16`, column `16 * (wave/2) + 4*(lane/16) + e`. It lives at byte `20,480 + 4 * (256 * (5*e + f) + s)` relative to `AddressWS`. LLVM's shared traversal assigns contiguous row fragments to a wave. The peer workspace helper converts its row fragment back to the writer's interleaved waves, while the shared output builder keeps the natural LLVM arrangement.

## LLVM implementation

`--emit-config k0-160x32-sk5-tree-pair --target gfx950 --output tree-pair.s` selects the explicit profile. The ordinary catalog guard remains in place. The new packet guard requires the exact tile, K extent, batch count and scheduling words, plus two non-null synchronization buffers.

The existing traversal and split planner produce the two coalesced K intervals. The existing LDS staging and MFMA builders produce both FP32 partials. The new workspace code publishes and folds one peer partial. Every lane of the owner wave acquires flag 1 before that wave reads the workspace. A workgroup barrier prevents the owner from clearing the flag before the other waves observe it. The final owner then invokes the ordinary output builder, applying alpha and beta once. LLVM emits agent-scope writeback before publishing and invalidate after polling, along with the workgroup barriers. The original writer uses coherent buffer instructions, waits and barriers for the corresponding protocol.

## Evidence

- The pinned writer and each LTO variant pass an integer fixture, a coordinate-unique workspace fixture, and a cancellation fixture. In the last case, an unsplit K loop would retain a small product that a rounded peer partial loses. Beta is active at 2, which catches applying it twice, and alpha is 0.5.
- Each replay checks 5,120 output cells and output padding, all 5,120 producer workspace cells, 5,120 untouched owner slots and both reset flags. The four negative packets set the dynamic flag, change the K iterations per workgroup, omit flags, or omit the workspace. All preserve D, both workspace slots and the flag array.
- Both LTO builds pass generation and ELF repeatability, the full packet/metadata comparison, and rocJitsu tests for all three Stream-K modes. Both previous Stream-K profiles and nine ordinary/preshuffled/mixed-precision profiles retain their exact assembly bytes in both LTO modes.
- The linked original uses 31,360 LDS bytes and has no private segment. The generated profile uses 29,568 LDS bytes and has no private segment. Its descriptor's next free VGPR counts are 200 with LTO off and 196 with LTO on, compared with 84 in the writer. These are code object measurements. Occupancy and timing require a physical device.

The reproduced scope is one full tile with two equal K intervals. General static partial scheduling, remainder tiles, more participants, dynamic scheduling, concurrent launches, and inter-XCD cache ordering and progress still need separate evidence. The original whole-tile K=0 issue remains unresolved in the standalone writer replay. The tree-pair fixtures use K=128.

Logs and patch are under `/tmp/tl-sk5-partial.lAtV6S`. The patch `stream-k-tree-pair-374b439ddcc.patch` was apply-checked against the product worktree. All implementation and tests above were run in scratch.
