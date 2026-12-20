# gfx1250 row 246 K6145 with twelve splits

The pinned StaticGrid partition counts 97 scheduled DepthU64 blocks for K6145. Rank 0 owns nine scheduled blocks. The remaining ranks own eight each. The final scheduled block contributes its one valid K element through the existing scalar tail mask.

| Rank | Scheduled block interval | Valid K interval |
| ---: | --- | --- |
| 0 | [0,9) | [0,576) |
| 1 | [9,17) | [576,1088) |
| 2 | [17,25) | [1088,1600) |
| 3 | [25,33) | [1600,2112) |
| 4 | [33,41) | [2112,2624) |
| 5 | [41,49) | [2624,3136) |
| 6 | [49,57) | [3136,3648) |
| 7 | [57,65) | [3648,4160) |
| 8 | [65,73) | [4160,4672) |
| 9 | [73,81) | [4672,5184) |
| 10 | [81,89) | [5184,5696) |
| 11 | [89,97) | [5696,6145) |

The dense FP32 workspace has 12 planes. Its element offset is `split*1024 + column*32 + row`. The converter symbol is `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1`. The packet passes actual split count 12, and the bounded replay allocates exactly the 12 planes plus guards. The four A/B stride pairs use the dense 6,145-element pitch, the padded 6,208-element pitch, or the two mixed combinations. Padded operands contain nonzero values beginning at the first K index outside the logical reduction.

Pinned Origami chooses grid12 at 49,152 bytes of available workspace and grid1 with tree reduction at 49,151 bytes. The launch packs header `[1,0,0x401,12]` and schedule `[97,0x51d07eaf,0x80000007,8,12,12]`. The stored shift includes the host's add indicator. The independent native scout marks all 97 K blocks and checks all 12 prefixes. Each stride pair matches all 12,288 FP32 partials and 1,024 final FP16 outputs with intact guards.

## Named profile

`k0-32x32-wmma32-static-parallel12-k6145-kk` supplies the extents, split count, and divider to the same LLVM range and stride code used for K4097. The shared fixture validates the complete launch with either native or LLVM images.

```bash
profile=k0-32x32-wmma32-static-parallel12-k6145-kk
build-OFF/generator-llvm-ordinary --emit-config "$profile" --target gfx1250 --output main.s
build-OFF/generator-llvm-ordinary --emit-converter "$profile" --target gfx1250 --output converter.s
ctest --test-dir build-OFF --output-on-failure --no-tests=error -R '^llvm-k0-gfx1250-static-parallel12-k6145'
```

With LTO on and off, the independent replay matches the native pair for all four A/B stride combinations and all 12 prefixes. The shared checks cover both signed-zero values, launch and output ABI, malformed inputs and deterministic assembly. Each mode passes 34 CTests. Sixteen earlier parallel assets, thirteen tree kernels, and the gfx950 pad-A32 holdout remain byte-identical. The named K6145 converter is also byte-identical to the existing PostGSU16 VW1 implementation.

The device runner compares the same explicitly selected writer
solution with LLVM on all four stride pairs.
[Device commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)
[Linked image and replay receipts](gfx1250-static-row246-k6145.tsv)
