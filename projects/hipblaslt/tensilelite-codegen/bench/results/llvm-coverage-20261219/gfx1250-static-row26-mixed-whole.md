# gfx1250 StaticGrid with whole and split output tiles

The named `k0-64x32-wmma32-static-mixed-whole` profile reuses the same LLVM tile iterator and WMMA and peer builders for a three-tile result. Each workgroup finishes one whole tile. The middle tile still uses the existing publish, wait, add and flag reset protocol. The native row 26 replay matches all 6,144 FP16 output cells, all 2,048 FP32 peer slots, the untouched owner plane and owner flag, the reset producer flag and guards.

## Pinned host contract

The source remains pinned gfx1250 Equality HHS row 26, UID `0uZr0wJDoYJC`, from `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Use M192, N32, K256, FP16 A/B/C/D with FP32 accumulation, A contiguous M at stride192, B contiguous K at stride256, compact C/D strides and one strided batch. The host can select fixed grid 2 via `TENSILE_PERSISTENT_FIXED_GRID=2`, tree reduction via `TENSILE_PERSISTENT_DYNAMIC_GRID=0`, and the default `TENSILE_STREAMK_FULL_TILES=1`. The fixture uses identity WGM/XCC, zero stagger and regular nonuniform-summation-order packing. The relevant pinned sources are `Tensile/AMDGPU.hpp` around lines 332 and 361, `ContractionSolution.cpp` around lines 6005 and 7263, and `StreamK.cpp` around line 44. [Native writer capture and source links](gfx1250-static-row26.md)

Since `tiles > grid` and `3 % 2 = 1`, the pinned host computes `skTiles = min(2 × 1 + 1, 3) = 3`. Four DepthU64 K blocks per tile give 12 total flat steps. The header is `[1,0,0x401,2]` and the six static words are `[4,0x40000000,0,6,2,3]`. The two workgroups cover `[0,6)` and `[6,12)`.

| Output tile | Workgroup 0 | Workgroup 1 |
| --- | --- | --- |
| 0 | Compute all four K blocks and store D directly. | — |
| 1 | Compute blocks 0 and 1, consume the peer plane, and store D. | Compute blocks 2 and 3, publish plane 1, set flag 1. |
| 2 | — | Compute all four K blocks and store D directly. |

The producer writes at `AddressWS + 8192` and publishes `AddressFlags + 4`. The native and LLVM replays check the untouched 8,192-byte owner plane and preserve a nonzero guard in owner flag 0. Each output tile gets different input weights, so stale state or an incorrect tile index changes the FP16 result.

## Shared generator change

When the admitted worker chunk can encompass a whole tile, the builder checks that the local K interval starts at zero and reaches the tile end. Complete tiles take the shared epilogue directly. Partial tiles use the existing peer fold, and both branches meet at the same output block. All profiles reuse the flat interval cursor, clipped K range and workspace address mapping. The production increment adds 47 lines and removes 3 across four files. Catalog admission remains closed. GPU timings remain unmeasured.

## Run the check

```sh
generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-mixed-whole \
  --target gfx1250 --output row26-whole.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row26-whole.s -o row26-whole.o
ld.lld -shared --no-undefined row26-whole.o -o row26-whole.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE row26-whole.hsaco \
  tensilelite_stream_k_static_wmma_mixed_whole --gfx1250-static-row26-mixed-whole
```

The `--gfx1250-static-row26-mixed-whole-reject` fixture supplies `SKItersPerWG=1` in place of 6 and leaves data buffers unmapped. Completion with intact bounds proves rejection before accessing operands, D, workspace or flags. The native image remains the earlier separately syntax-normalized artifact.

## Final verification

| Check | Device LTO off | Device LTO on |
| --- | --- | --- |
| Native full and split output values, peer plane, flags and guards | Passed | Passed |
| Native v3 argument records and geometry | 41/41, 216 bytes, wave32/WG128 | 41/41, 216 bytes, wave32/WG128 |
| Repeated `.s`, `.o` and `.hsaco` | Identical | Identical |
| Previous assemblies unchanged | 25 gfx1250 and 3 gfx950 | 25 gfx1250 and 3 gfx950 |
| Focused CTests | 13/13 passed | 13/13 passed |
| ELF VGPRs / SGPRs | 209 / 80 | 169 / 80 |
