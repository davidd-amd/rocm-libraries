# gfx1250 row 246 with 17 split planes

K8641 passes the pinned native comparison in both device LTO builds. It exercises the first 17-plane parallel schedule for the forced 32×32 row 246 geometry. The named LLVM main uses the existing StaticGrid traversal. Its converter reuses the ordered FP32 fold and FP16 epilogue and emits a distinct 17-plane artifact under the original external symbol and launch ABI.

## Launch and workspace

| Workspace available | Groups | Schedule words | Workspace written | D writer |
| --- | ---: | --- | ---: | --- |
| 69,631 B | 1 | `[136, 0xf0f0f0f1, 7, 136, 1, 1]` | 0 B | Main kernel |
| 69,632 B | 17 | `[136, 0xf0f0f0f1, 7, 8, 17, 17]` | 69,632 B | Converter |

The pinned 96-CU policy tested here fixes row 246's geometry. Its Equality catalog entry is M32 N32 batch4096 K192, so the K8641 profile remains explicit. The kernel packet header is `[1, 0, 0x401, grid]`. The tree case passes a nonzero synchronizer marker. The parallel case passes null flags and binds C and D in the main packet to the dense FP32 workspace. Rank `r` handles blocks `[8*r, 8*r+8)`, and the final block reads one valid K element.

## Converter contract

At 1,024 outputs the native host launches four 256-thread groups with VW1. It rounds the 17 runtime planes up to 32 for symbol selection, caps the suffix at the writer's unroll chunk width of 16, and writes the actual count 17 into the packet. `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1` reads the 17th plane using its remainder path. The archive supplies that exact symbol and a 384-byte kernel argument segment with 128 explicit bytes.

The prior LLVM PostGSU16 artifact accepts 12 or 16 runtime planes. When given 17, both builds fail the D comparison at the first output. The new artifact takes the exact 17 count and applies the same ascending-plane addition before alpha and beta. The final test term is fractional after a cancellation in plane 16, so summing it early or omitting it changes FP16 D. The direct converter test maps exactly 69,632 bytes of workspace. Invalid split counts, bad strides, batch mode and activation are tested with workspace and C unmapped.

## Native CPU proof

The pinned native high-workspace main and converter matched every recorded value for each pair of A/B pitches `(8704,8704)`, `(8641,8641)`, `(8641,8704)`, and `(8704,8641)`. Every prefix from 1 through 17 checks the exact set of published workspace planes. The final launch verifies 17,408 FP32 partials and 1,024 FP16 D cells, with independent rank contributions and nonzero padding beyond K. The low-workspace grid1 launch writes all D directly and leaves the workspace, flags and guards alone.

## LLVM CPU proof

All four targeted CTests passed per build. An independent replay matches native for all pitches and prefixes. A separate converter replay matches the native order-sensitive outputs with exactly 17 mapped planes and rejects malformed arguments with C and workspace unmapped. The 41 main argument entries and 18 converter entries each match their pinned native table. Both images reproduce byte-for-byte on repeated generation within a mode. All 33 prior StaticGrid assembly outputs remain byte-identical in each mode.

## GPU command

Use the row 246 archive for writer revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The shared benchmark recipe includes this command. It verifies the native and LLVM pairs for all four pitches before timing both kernels together. Run it for each device LTO build on a gfx1250. The strict HIP host build and command-line check passed locally. Physical GPU execution and timing remain unmeasured.

```bash
compare_row246 k0-32x32-wmma32-static-parallel17-k8641-kk --gfx1250-row246-parallel17-k8641
```

[Device commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs) · [Verification receipts](gfx1250-static-row246-k8641.tsv)
