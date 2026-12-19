# gfx950 Stream-K mixed whole and two-part tiles

The linked catalog writer and both LLVM LTO builds agree on all 55,180 D cells across three launches that contain both whole and split tiles. The cancellation cases verify that whole tiles use the full K accumulation and split tiles keep the writer's rounding across two partials. Each output applies beta once.

The launch uses the original 216-byte hybrid packet from gfx950 HSS Origami solution 31 at ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417`. With T total tiles, S split tiles, B=ceil(K/32) and G workgroups, the six words at byte 72 are `{B, T+S, 0x40000000|S, 2, floor(B/2), G}`. The header is `{1, 0, 0x2000, G}`. This corresponds to the original host's explicit mixed-tile override on launches that permit different summation orders across tiles. The normal host policy can still choose all whole or all split.

The first T−S tiles are whole. The suffix of S tiles has two K parts each. The dispatcher decodes both cases and passes a contiguous K interval to the existing tile body. Only the split suffix uses workspace and the arrival protocol. Both paths converge on the ordinary output builder. Relative split tile s uses arrival word `AddressFlags+1024+4*s` and FP32 workspace slots `2*s` and `2*s+1` from `AddressWS`. Their original lane ordering is shared with the all-split profile.

| M×N×K | Batches | Whole/split tiles | Items / workgroups | Exact D cells |
| --- | ---: | ---: | ---: | ---: |
| 320×32×128 | 1 | 1 / 1 | 3 / 3 | 10,240 |
| 321×35×127 | 2 | 9 / 3 | 15 / 9 | 22,470 |
| 321×35×65 | 2 | 9 / 3 | 15 / 9 | 22,470 |

The routing traces confirm exactly one queue claim per item, one termination claim per workgroup, and exactly two arrivals for each split tile from the expected queues. They also confirm whole tiles issue no arrival atomic. Every fixture checks valid workspace values, output padding and counter reset. The four rejection cases cover all-whole and all-split packets, a bad item count and missing workspace.

Both LTO CTests pass the linked and relocatable ABI checks, repeatability, and previous modes' replay. Thirty old-profile assembly comparisons match exactly, including the all-split profile with all supported K-block intervals. The generated descriptor uses 29,572 LDS bytes, no private segment, and next-free VGPR values of 248/264 without/with LTO. Physical scheduling, cache ordering and timing remain open.

Select the explicit profile with `--emit-config k0-160x32-sk5-mixed-split2 --target gfx950`. The ordinary catalog path continues to reject Stream-K selection. Run the ABI and numerical checks with `ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k' --output-on-failure` in both LTO builds.
