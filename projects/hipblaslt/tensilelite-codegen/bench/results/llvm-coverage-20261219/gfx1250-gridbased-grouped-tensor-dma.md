# Tensor DMA staging for gfx1250 grouped K1

The paired A+B variant issued about 17% fewer wave instructions than
full-depth B-only staging on the same mixed CPU workload. It stages both
operands in 32 KiB of LDS and waits once for each pair of transfers.
Both packed and external inputs match the pinned writer and CPU GEMM
with device LTO off and on. GPU timing remains pending.

The existing K/N HSS request uses a 32×32 tile, four wave32s and
DepthU256. The denominator for each comparison is the same fixture and
argument route. The packed CPU replay reported these wave-instruction
counts.

| Variant | LTO off | LTO on | Fixed LDS |
| --- | ---: | ---: | ---: |
| Pinned writer | 73,684 | 73,684 | 64 KiB |
| LLVM scalar | 353,438 | 353,448 | 0 |
| LLVM B per DepthU | 289,387 | 290,381 | 16 KiB |
| LLVM A+B per DepthU | 239,568 | 241,766 | 32 KiB |

The current LLVM path reuses grouped launch decoding, tile traversal,
prefetch, WMMA and output. The opt-in settings vary how each complete
tile acquires its A and B operands. A workgroup with an incomplete tile,
incomplete DepthU or an ineligible address uses the existing scalar
operand reader for that tile. Both operands use scalar reads if the
paired A+B variant cannot stage them together.

| Mode | Data staged | Synchronization |
| --- | --- | --- |
| `b-step` | One 32×32 B panel per physical K32 step | A producer issues and waits for B, and the workgroup publishes the LDS contents and releases the slot before reuse. |
| `b-depth` | One 32×256 B panel per complete DepthU | Each group of eight K32 steps shares the copy and the publication and release barriers. |
| `ab-depth` | One 256×32 A panel plus one 32×256 B panel per complete DepthU | A single producer issues both copies, waits once and publishes both to the workgroup. |

On a separate matched nine-record CPU workload, changing B from
physical-K32 to full-DepthU staging reduced Tensor DMA issues and waits
from 104 to 13 and workgroup barrier signals from 832 to 104. Total
issued wave instructions decreased about 0.23% in both LTO modes. The
address arithmetic for shared reads offsets most of the smaller
synchronization count. [B issue counts by route](gfx1250-gridbased-grouped-tensor-b-instructions.tsv)

The paired ten-record fixture checks 18,432 output values and 3,879
untouched padding slots per route, including nonzero tile and batch
origins, addresses above 4 GiB, misalignments and tails. The CPU memory
observer confirms 13 A and 13 B transfer footprints and 1,664 LDS wave
reads. Removing the tensor wait or either workgroup barrier produces a
race. A separate faulty A fragment offset changes D with clean race
output. The pinned launch contract retains all 29 argument fields.
[A+B issue counts by route](gfx1250-gridbased-grouped-tensor-ab-instructions.tsv) · [Verified linked images](gfx1250-gridbased-grouped-tensor-dma.tsv)

Use `TL_LLVM_GFX1250_K1_TENSOR_DMA=off|b-step|b-depth|ab-depth` at
configure time with scalar software staging, cooperative A disabled and
the pinned ROCm LLVM SDK. The eight builds reproduce the pinned YAML
and their named configuration output. The three enabled options
preserve the earlier output of nine unrelated profiles in both LTO modes.
The device runner checks every requested LTO and staging pair before
collecting any timing samples. [Pinned reference and GPU commands](gfx1250-gridbased-grouped-device.md)
