# gfx1250 row 26 K and column tails

The `k0-64x32-wmma32-static-cross-tile-tails` profile reuses the two-tile StaticGrid builder with four combinations of N and K at M128. Both device-LTO builds match the pinned writer’s FP16 output, both full FP32 workspace planes, and completion flags. The tail probes fill physical padding with nonzero values to catch a missing N or K mask.

| M × N × K | Boundary checked | Exact D values | Exact peer workspace slots |
| --- | --- | ---: | ---: |
| 128 × 32 × 256 | Aligned control | 4,096 | 4,096 |
| 128 × 32 × 209 | 17 active K elements in the final DepthU64 block | 4,096 | 4,096 |
| 128 × 29 × 256 | Three inactive columns in each producer plane | 3,712 | 4,096 |
| 128 × 29 × 209 | Both boundaries in the same launch | 3,712 | 4,096 |

## Launch and reuse

All four cases use FP16 A/B/C/D and FP32 accumulation, with A contiguous M, B contiguous K, A stride128, B stride256, compact C/D strides, one strided batch, grid3 and WG128 on gfx1250. K209 and K256 each occupy four logical K steps per tile. The packet retains header `[1,0,0x401,3]` and schedule `[4,0x40000000,0,2,3,2]`. The three flat intervals remain `[0,3)`, `[3,6)` and `[6,8)`. The middle workgroup publishes tile 0, advances to tile 1 and consumes rank 2’s contribution there. [Cross-tile role proof](gfx1250-static-row26-cross-tile.md)

The request adds typed N29 and K209 alternatives and checks padded B stride256. The shared K-range builder clips the last logical block to physical K. The existing WMMA load masks make missing K elements and inactive columns contribute zero to the published planes. The combined-tail rejection changes `SKItersPerWG` from 2 to 1 with the data addresses unmapped. The simulator allows the kernarg reads needed for validation and rejects any subsequent data access.

The separate profile preserves the M97/M128 cross-tile binary and the one-tile pair and three-workgroup binaries. It admits exactly the four listed shapes. The current profile accepts the existing unfused output fields with active alpha/beta. Catalog admission remains closed, and hardware timings remain unmeasured.

## Run the check

```sh
generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-cross-tile-tails \
  --target gfx1250 --output row26-tails.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row26-tails.s -o row26-tails.o
ld.lld -shared --no-undefined row26-tails.o -o row26-tails.hsaco
for fixture in cross-tile cross-tile-k-tail cross-tile-n-tail cross-tile-kn-tail cross-tile-kn-tail-reject; do
  TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE row26-tails.hsaco \
    tensilelite_stream_k_static_wmma_cross_tile_tails "--gfx1250-static-row26-$fixture"
done
```

The pinned normalized source image is unchanged and was produced from gfx1250 Equality HHS row 26 with writer `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. [Native preparation](gfx1250-static-row26.md)


## Final verification

| Check | Device LTO off | Device LTO on |
| --- | --- | --- |
| Native numerical and bounds proof | All four shapes passed | All four shapes passed |
| v3 argument records, segment, workgroup | 41/41, 216 bytes, 128 threads | 41/41, 216 bytes, 128 threads |
| Repeated assembly, relocatable object and linked image | Identical | Identical |
| Earlier assembly holdouts | 24 gfx1250 and 3 gfx950 identical | 24 gfx1250 and 3 gfx950 identical |
| Focused CTests | 11/11 passed | 11/11 passed |
| ELF VGPRs / SGPRs | 157 / 107 | 168 / 104 |
