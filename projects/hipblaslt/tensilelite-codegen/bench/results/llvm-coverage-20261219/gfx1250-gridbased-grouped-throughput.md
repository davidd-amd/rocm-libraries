# Grouped gfx1250 staging on 192 workgroups

Cooperative B issued fewer instructions than paired Tensor DMA on
the same 192-workgroup CPU replay in both LTO modes. The pinned writer
issued the fewest in this set. GPU timing remains pending.
[Device correctness and timing commands](gfx1250-gridbased-grouped-device.md)

The 256×384 and 384×256 output records each contribute 96 complete
tiles at K1024, with aligned padded pitches and nonzero beta.
The verified GPU runner reports launch time and effective TFLOP/s for
402,653,184 conventional GEMM operations per dispatch.

| Packed replay arm | Wave issues, LTO off | Wave issues, LTO on |
| --- | ---: | ---: |
| Pinned writer | 947,328 | 947,328 |
| LLVM Scalar | 10,267,776 | 10,234,368 |
| LLVM Direct transpose | 1,618,560 | 1,779,456 |
| LLVM Cooperative B | 1,742,208 | 1,866,240 |
| LLVM Cooperative A+B | 1,785,216 | 1,892,352 |
| LLVM Tensor B per K32 | 6,680,832 | 6,691,968 |
| LLVM Tensor B per DepthU | 6,675,456 | 6,686,592 |
| LLVM Tensor A+B per DepthU | 2,904,960 | 2,946,048 |

All 30 replays match exactly 196,608 D values and preserve 4,528
untouched padding slots, allocation guards and the grouped packet.
This covers the pinned writer and seven LLVM staging settings on both
packed and external routes with both LLVM LTO builds. The CPU race
checker reported no races. [Full CPU matrix](gfx1250-gridbased-grouped-throughput-cpu.tsv)

The HIP mock exercised all 14 build selections, decoded the real
packed tile prefix `[0, 96]`, checked alternating launch order and
withheld timing output after a failed postcheck or invalid sample order.
