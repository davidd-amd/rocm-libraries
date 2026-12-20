# gfx1250 HHS row 26 across two tiles

The named LLVM kernel reuses the existing WMMA reduction and peer workspace protocol for the case where one workgroup contributes to two different output tiles. The pinned writer and LLVM match all D values and both FP32 partial planes for aligned M128 and ragged M97. Both launches use N32, K256, grid 3, DepthU64 and the same v3 216-byte packet. Catalog admission remains closed.

| Workgroup | Flat K steps | First task | Next task |
| --- | --- | --- | --- |
| 0 | `[0,3)` | Compute the leading part of tile 0 and consume workgroup 1’s FP32 partial. | Finish. |
| 1 | `[3,6)` | Publish tile 0’s last DepthU64 block to workspace plane 1 and set flag 1. | Compute the leading part of tile 1, consume plane 2 and finish D. |
| 2 | `[6,8)` | Publish tile 1’s last two blocks to workspace plane 2 and set flag 2. | Finish. |

The pinned host assigns `8 / 3 = 2` base K steps and gives the two remaining steps to the earliest workgroups. Kernarg header words are `[1,0,0x401,3]`. Schedule words are `[4,0x40000000,0,2,3,2]`. The workspace planes start at `AddressWS + 8192` and `AddressWS + 16384`, with flags at `AddressFlags + 4` and `AddressFlags + 8`. The two owners clear the corresponding flags after consuming each complete plane. [Pinned native source and capture](gfx1250-static-row26.md)

## Implementation boundary

The builder clips each workgroup’s flat K interval at the current tile boundary and passes local bounds to the existing reduction. It advances the cursor when another part remains. A nonzero local start selects the existing producer branch and publishes to that workgroup’s own plane. A zero start in this admitted partition selects the owner branch and waits for the next workgroup’s plane. The workspace builder converts absolute M coordinates to tile-local rows before applying the verified native WMMA layout. The existing one-tile pair and three-workgroup configurations still use their prior launch and output paths.

The named request admits M128 and M97 with padded A stride128, B stride256 and compact C/D strides. The existing launch gate requires one batch, A contiguous M, B contiguous K, FP16 A/B/C/D and no bias, scale vector or activation. The malformed schedule test changes the base chunk from 2 to 1 and provides no mapped operand, output, flag or workspace buffers.

## Reproduce

```sh
generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-cross-tile \
  --target gfx1250 --output row26-cross.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row26-cross.s -o row26-cross.o
ld.lld -shared --no-undefined row26-cross.o -o row26-cross.hsaco
for fixture in cross-tile cross-tile-edge cross-tile-reject; do
  TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE row26-cross.hsaco \
    tensilelite_stream_k_static_wmma_cross_tile "--gfx1250-static-row26-$fixture"
done
```

The aligned fixture checks 4,096 D values. The M97 fixture checks 3,104 and verifies zero contributions beyond the active rows of the second workspace plane. Both check all 4,096 FP32 peer slots, the untouched owner plane, both resets and padding sentinels. The writer capture was assembled separately by normalizing its 193 low-half operand spellings with pinned ROCm 7.2.4, as recorded in the original native report.

The next structural extension would handle a workgroup whose interval contains a whole tile. That path needs to identify a complete tile before entering the peer wait. The proven two-tile profile has exactly one peer per tile. Hardware throughput remains unmeasured.

## Final verification

| Check | Device LTO off | Device LTO on |
| --- | --- | --- |
| Native aligned and ragged outputs, workspace and flags | Passed | Passed |
| Argument records, kernarg bytes and workgroup size | 41/41, 216, 128 | 41/41, 216, 128 |
| Repeated `.s`, `.o` and linked `.hsaco` | Identical | Identical |
| Existing gfx1250 and gfx950 assemblies preserved | 23 and 3 | 23 and 3 |
| Focused CTest suite | 9/9 passed | 9/9 passed |
| Reported VGPRs / SGPRs | 206 / 74 | 166 / 74 |

The production increment adds 115 lines and removes 31 across five files.
