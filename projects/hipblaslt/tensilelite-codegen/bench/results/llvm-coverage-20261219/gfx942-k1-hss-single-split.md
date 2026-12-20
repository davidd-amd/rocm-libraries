# Named single-split HSS kernels for gfx942

The two 16×192 DepthU32 HSS configurations admit packed and external grouped launches with GSU1. They use the existing `grouped_single_split` launch restriction and the same LDS, MFMA16 fragment and output builders as the other 16×192 kernels. The named configurations are explicit about the restricted packet values. The YAML inspector still admits the same 488 rows in the pinned 16,659-row sample. All 976 earlier YAML assemblies are byte-identical across the two device LTO builds. [Native and LLVM artifact receipts](gfx942-k1-hss-single-split-native.tsv)

## What removed the spills

The unrestricted HSS function has separate reduction and output paths for multi-split launches. The single-split launch guard lets LLVM remove the FP32 split-workspace output and simplify the K-partition setup ahead of the reduction. In the LTO-on IR, the split index remains, while the comparisons and selects used to choose the multi-split K interval become a single zero-index test and offset calculation. The resulting kernels use 49,280 bytes of LDS, 260 or 264 VGPRs with LTO off or on, and zero spills or private scratch bytes.

The experiment used temporary pre-optimization IR mutations to isolate each condition. Both B layouts report the same scalar spill counts.

| Conditions LLVM sees | SGPR spills, device LTO off / on |
| --- | ---: |
| Unrestricted launch | 8 / 7 |
| Packed or external only | 2 / 7 |
| GSU1 only | 0 / 0 |
| FP32 workspace output branch removed only | 0 / 4 |
| Packed or external and GSU1 | 0 / 0 |

The unrestricted kernels save and restore scalar registers in vector lanes using `v_writelane_b32` and `v_readlane_b32`. All reported spill counts are scalar, and the unrestricted objects have zero private scratch bytes. The production configuration uses the existing launch restriction without IR mutations.

## Host contract and proof

The pinned HSS sources use grouped GEMM, support user arguments and set GlobalSplitU to 1. In `projects/hipblaslt/tensilelite/src/ContractionSolution.cpp` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, `kernelArgs` packs the route in the high two bits of the count (line 2024). The universal grouped launcher uses HBM records or an explicit DeviceUserArguments pointer (line 3773), and default GSU comes from the source mapping (line 1669). Both the grouped host and device-user-argument entry points also accept an explicit GSU override. These named configurations cover the pinned default of one split.

Pinned native captures for K/N HSS158 and K/K HSS152 used writer `72b46468583fbf282b8b207e756133547aefc3ad`. The generated and original GPU objects match all 29 fields of the 144-byte v3 packet and preload 11 words from offset zero. Both LTO builds pass packed and external CPU replay against the original, comparing 142,774 D values and 131,482 untouched slots per pair. Tests include K and tile tails, sparse groups, a truncated workgroup grid, and deliberately malformed operand and bias records.

The separate launch guard test passes a valid ordinary packet and both grouped routes with GSU2. The restricted code issues no routed buffer reads or writes, and preserves all 9,408 ordinary D slots and 46,174 D slots for each GSU2 route, along with the allocation and argument workspace guards. The unrestricted LLVM image triggers the same ordinary-launch access detector.

## Reproduce

```sh
"$GENERATOR" --emit-config "k1-16x192-mfma16-hss-k-${B_AXIS}-depth32-grouped-single-split" \
  --target gfx942 --output selected.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-fragmented 16x192 hss "$AXES" 32
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-grouped-single-split "$AXES"
```

Use `B_AXIS=n` and `AXES=kn` for HSS158 or `B_AXIS=k` and `AXES=kk` for HSS152. Source files are `aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize`.
