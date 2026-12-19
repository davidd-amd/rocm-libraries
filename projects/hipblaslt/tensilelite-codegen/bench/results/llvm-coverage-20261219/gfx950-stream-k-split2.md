# gfx950 Stream-K two-part tiles with arbitrary K block counts

The original gfx950 HSS Origami writer and both LLVM LTO builds match 141,080 output cells and 282,160 valid FP32 partial values across nine launches. In addition to K=128, replay covers K=33, 65, 95, 96, 127, 191 and 257, including M/N edges, two batches, and 24 work items over 9 workgroups.

## What we reused

The original host splits the ceiling of K divided by DepthU 32. When the block count is odd, the first part gets one extra block. At K=65, the ranges must be [0,64) and [64,65). The GSU planner divides full K blocks first and would use [0,32) and [32,65). A new internal builder, `emit_contiguous_k_range`, takes each part's recorded block interval and supplies the existing LDS/MFMA builder with its full blocks and any terminal tail. The queue, tile traversal, arrival protocol, writer's workspace ordering, and final output all reuse existing builders.

## Packet and storage

The pinned reference is solution 31 at ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. Its linked SHA-256 is `09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d`. With B=ceil(K/32), T tiles across batches, and G workgroups, the six hybrid words at byte 72 of the 216-byte packet are `{B, 2*T, 0x40000000|T, 2, floor(B/2), G}`. The launch header is `{1, 0, 0x2000, G}`. The named profile accepts B≥2, T≥2 and `min(2*T,8)≤G≤2*T`.

The counter prefix has eight 128-byte lines. Each tile adds one zero-initialized arrival dword. The caller allocates `40,960*T` workspace bytes. Part p of tile t uses workspace slot `2*t+p`. Queue item i selects tile `i/2` and part `i%2`. The last arrival uses the ordinary output builder once with the combined sum.

## CPU proof

- The original and both LTO variants agree on each output, each valid FP32 partial, output padding, queue and arrival counters, and the workspace tail guard. Two cancellation fixtures distinguish ordered split accumulation from an unsplit loop. Beta is active.
- Routing callbacks confirm each workgroup touches its expected queue. Queue claims are exactly the assigned items plus one exit per workgroup. Each tile's arrival address receives exactly two atomics from the two expected worker queues. The report includes the separate routed-event logs for the original and both LLVM artifacts.
- Both LTO modes pass ELF/assembly repeatability and the 216-byte argument comparison. Five malformed packets preserve output, workspace and counters. All five previous Stream-K and nine representative ordinary/preshuffled/FP8 profiles retain their exact assembly bytes in both modes.
- The generated descriptors report 29,572 LDS bytes, no private segment, and next-free VGPR counts of 260/264 without/with LTO. The pinned writer reports 31,360 LDS bytes and next-free VGPR 84. Hardware occupancy, cross-XCD coherence and runtime performance remain to be measured.

Use `generator-llvm-ordinary --emit-config k0-160x32-sk5-split2 --target gfx950 --output split2.s`. Pinned source, test logs, and the apply-checked patch are under `/tmp/tl-sk5-split2-ranges.ORcvKj`. The profile is explicitly selected. The ordinary catalog reader continues to reject Stream-K.
