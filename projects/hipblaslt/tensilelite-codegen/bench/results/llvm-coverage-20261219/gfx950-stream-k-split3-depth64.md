# gfx950 Stream-K ordered three-part reduction with DepthU64

The linked writer for HSS Origami solution 111 and both standalone LLVM builds agree on 75,177 output cells and 225,531 valid FP32 workspace values across four workloads. The held-out 481×67×193 problem includes M and N edges, a one-element K tail and 36 work items over 11 workgroups. Routing assigns each tile three arrivals and one output-writing workgroup.

This addition selects a 64-element K block in the existing three-part configuration. It reuses the dynamic queue, contiguous K-block intervals, LDS/MFMA reduction, ordered local-accumulator fold, and final output builders. The existing LDS builder chooses two MFMA32 steps per block. The production delta adds the configuration, CLI selection and symbol. It adds no new lowering algorithm.

The pinned source is `gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml` from ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417`, source SHA-256 `63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d`. The linked writer SHA-256 is `b933851087fb61f82fc9910047ff3797483133735ae242ec81138fcc94d8aa93`. The host computes B=ceil(K/64), with the same three-part hybrid packet fields and allocation formula as the DepthU32 profile.

## Evidence

| M×N×K | Batches | Tile/item/workgroup count | Matched D cells |
| --- | ---: | ---: | ---: |
| 320×32×448 | 1 | 2 / 6 / 6 | 10,240 |
| 321×35×257 | 2 | 12 / 36 / 9 | 22,470 |
| 320×32×129 | 1 | 2 / 6 / 6 | 10,240 |
| 481×67×193 | 1 | 12 / 36 / 11 | 32,227 |

Each positive uses a cancellation witness and active beta. Both LLVM builds and the writer match the exact output and valid workspace values, check buffer padding and bounds, and reset queue and arrival counters. Six bad packets preserve every buffer. They cover mixed tiles, a wrong item count, a wrong block count, an uncovered queue, missing workspace and fewer K blocks than parts.

The linked notes expose the same version-3, 216-byte launch packet with all 41 argument names, offsets, sizes and types. The writer and generated descriptors also agree on 13 user SGPRs, the kernarg pointer, wave64, workgroup IDs and 11 preloaded dwords. The writer reports 216 in metadata and zero in the descriptor's size field. LLVM sets both fields to 216. The writer uses 29,952 LDS bytes. LLVM uses 59,140 bytes with no private segment and next-free VGPR values of 412/404 with LTO off/on. Resource use and CPU replay do not establish physical GPU timing or occupancy.

| Build | Linked SHA-256 |
| --- | --- |
| LLVM device LTO off | `c7439f021e8059bec87cf7b61c7b14d893e97dbc7fdcb0d9304f1a3ecb1a0a2f` |
| LLVM device LTO on | `72390f533f6ef3274f7265c6d586f10e146ec1c13544aaf97fe63eca91adf97a` |

Select the scratch profile with `--emit-config k0-160x32-sk5-split3-depth64 --target gfx950`. Build and replay receipts are under `/tmp/tl-sk5-depth64.4s7VQk`. The ordinary YAML selection remains gated. The patch is relative to the preferred three-part local-fold implementation.
