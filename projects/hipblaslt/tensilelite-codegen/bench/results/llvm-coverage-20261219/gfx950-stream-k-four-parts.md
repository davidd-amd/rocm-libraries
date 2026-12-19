# gfx950 Stream-K four-part scope

The pinned gfx950 HSS Origami writer supports four ordered FP32 partials per output tile. It passed four independent CPU replay workloads with active beta. Both existing three-part LLVM images rejected the valid four-part packets without changing output, workspace or flags. Four-part code generation is an open workload gap.

## Pinned host and writer

Origami HSS row 162 at ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417` uses gfx950, a 160×32 output tile, DepthU128, 256 workitems, FP16 inputs, FP32 output and hybrid Stream-K. The original linked image SHA-256 is `9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae`.

The pinned `StreamK::Dynamic::computeSplit` and `partIterRange` were compiled from their original source bodies. The host selects four parts with `staticGrid = 4 × tiles`, the uneven-parts protocol, four or more logical K blocks and sufficient flag/workspace capacity. An allocation one slot or one byte below each limit falls back to whole tiles. At K=257, the solver selects three parts when four are requested. The same linked writer image accepts each replayed part count.

| M × N × K, batches | Launch words at byte 72 | K element range per part | FP32 workspace |
|---|---|---|---|
| 320 × 32 × 385, 1 | `{4,8,0x40000002,4,1,8}` | `[0,128), [128,256), [256,384), [384,385)` | 163,840 B |
| 321 × 35 × 513, 2 | `{5,48,0x4000000c,4,1,11}` | `[0,256), [256,384), [384,512), [512,513)` | 983,040 B |
| 320 × 32 × 1280, 1 | `{10,8,0x40000002,4,2,8}` | `[0,384), [384,768), [768,1024), [1024,1280)` | 163,840 B |
| 481 × 67 × 897, 1 | `{8,48,0x4000000c,4,2,11}` | `[0,256), [256,512), [512,768), [768,897)` | 983,040 B |

The six dwords are iterations per tile, total items, hybrid flag with split-tile count, partials per tile, base iterations per item and launch grid. The packet starts `{1,0,0x2000,grid}`. Offset 104 contains the FP32 workspace address. A workspace slot is 20,480 bytes and indexed by `tile × parts + part`. Offset 64 points to eight 128-byte queue counter lines followed by one arrival counter per split tile.

## What the replay proved

- The writer matched 75,177 D values and 300,708 valid FP32 partial values. Buffer padding stayed intact. Queue flags and arrivals returned to their initial values.
- Exact binary16 inputs generate FP32 partials `(+2^28, -2^28, 1, 3)` on even rows and `(+2^28, 1, -2^28, 3)` on odd rows. The ordered left fold yields 4 and 3. Left and right association differ. On odd rows a balanced tree also yields 0. The oracle validates the recorded D after alpha and beta, so an incorrect fold or duplicate beta application changes the result.
- The native writer receives 112 work-item claims, 38 termination claims and 112 arrivals across the four runs, with one arrival per partial. The trace checks the XCD queue for every claim and reports zero routed scratch bytes.
- LTO on and off LLVM images for three partials both leave D, every workspace slot and all counters unchanged when given these valid four-part packets. Neither image issues a queue or arrival atomic for them.

## Reusable implementation boundary

Carry a checked part count in one typed all-tiles dynamic schedule. Its first accepted values would be two, three and four. The same count drives packet validation, queue ordinal decoding, workspace indexing, arrival wrap and ordered folding. Use the existing quotient-and-remainder partition for every permitted count above two. The existing two-part IR keeps its byte-for-byte proof, and the 128→32 staging geometry remains independent of part count. The final arrival reuses its local accumulator and reads the other FP32 slots in ascending part order. Keep the host packet format 216 bytes and use a release before publishing arrival, followed by acquire on the final writer.

Validation for the first LLVM implementation can reuse the four writer packets, the two FP32 association controls, an underfilled K and workspace check, both LTO modes, and whole-assembly comparison of the existing two- and three-part requests. Physical GPU execution and timing require a device run.
