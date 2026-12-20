# gfx1250 row 246 at the 16-split boundary

K8193 passed the pinned native comparison in both LTO builds for all four operand stride pairs. It uses the same StaticGrid interval logic, operand stride checks, and PostGSU16 VW1 converter as the earlier cases. The production patch adds one named configuration with 129 DepthU64 blocks on 16 workgroups. Rank 0 gets block interval `[0,9)`. Each rank `r` from 1 through 15 gets `[8*r+1, 8*r+9)`. Rank 15 reaches the final valid K element and masks the remaining elements of its last block. The main packet uses header `[1,0,0x401,16]` and schedule `[129,0x0fe03f81,3,8,16,16]`.

## Host cutovers

The table uses the pinned 96-CU Origami policy with row 246 fixed. Its actual Equality entry maps only M32 N32 batch4096 K192 to solution 246. The full pinned catalog has a null range table.

| M × N | Batches | K | Parallel grid | Splits per tile | Workspace limit that enables parallel |
| --- | ---: | ---: | ---: | ---: | ---: |
| 32×32 | 1 | 8128 | 15 | 15 | 61,440 B |
| 32×32 | 1 | 8129–8640 | 16 | 16 | 65,536 B |
| 32×32 | 1 | 8641 | 17 | 17 | 69,632 B |
| 63×33 | 2 | 4097 | 64 | 8 | 262,144 B |
| 63×33 | 2 | 8193 | 96 | 12 | 393,216 B |

For 32×32, the host budgets 4,096 bytes per workgroup and falls back to grid1 tree at one byte below each listed threshold. K8641 needs 17 split planes. The current LLVM converter accepts actual split counts 8, 12, or 16 for the 32×32 case. For the batched shape, the forced policy caps the grid at 96 CUs and splits its eight spatial tiles at most 12 ways. The probed batched cases have no exact row 246 catalog entry. The current K0 parallel converter requires one batch, and the batched StaticGrid path requires whole data-parallel batches per worker.

## Native checks

Pinned native row 246 passed all 16 raw workgroup prefixes, all 16,384 FP32 partials, and all 1,024 FP16 D values for each of the four stride pairs. The operands use 8,193 or 8,256 elements independently for A and B. The scout marks all 129 blocks, including the final partial block, and fills all padding with nonzero canaries. It runs the original `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1` helper on exactly 16 mapped workspace planes.

## Device prerequisites

Use the pinned writer revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c` row 246 image bundle and its original symbol file. The shared benchmark recipe includes this invocation. The function generates and links the LLVM main and converter, verifies both pairs, and then times the two launches together. Run the script once for each generated LTO build you want to compare.

```bash
compare_row246 k0-32x32-wmma32-static-parallel16-k8193-kk --gfx1250-row246-parallel16-k8193
```

The shared HIP runner compiles with warnings treated as errors and recognizes the K8193 command. GPU execution and timing require a physical gfx1250.

Four targeted CTests passed per LTO build. The native and LLVM metadata tables match on all 41 main arguments in 216 bytes and 18 converter arguments in 384 bytes. The independent CPU replay matches native workspace, D and guards for all stride pairs. The shared replay also checks both signed zeros, malformed stride rejection, and every prefix. Both new images are byte-reproducible. All 31 earlier StaticGrid assembly outputs stay byte-for-byte identical per mode, including the converter reused by the new case.

[Device benchmark recipe](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)
[Linked image and replay receipts](gfx1250-static-row246-k8193.tsv)
