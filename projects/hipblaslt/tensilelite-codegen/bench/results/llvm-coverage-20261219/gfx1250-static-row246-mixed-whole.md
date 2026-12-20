# gfx1250 row 246 with whole and split tiles in one StaticGrid launch

For this launch, workgroups 0 and 1 each finish one whole output tile. Both also contribute to the middle tile, which uses row 246’s component-major workspace. The named LLVM candidate uses the shared interval cutter, whole-tile bypass, WMMA reduction, and peer fold. The production change defines the exact request and selects its ELF symbol.

## Pinned writer and host inputs

The [row 246 capture](gfx1250-static-row246.md) identifies catalog solution 246, UID `0uZr0wPdj0Ok`, writer commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, the native code object, and the 216-byte v3 packet. The same pinned HSACO, SHA-256 `870e6eccab357e1f05d99f5c2a8b75c19d8176565c755951962a60af77e50812`, runs the bounded witness.

The witness explicitly selects row 246 and uses M96, N32, K256 and one strided batch. A and B are K-contiguous with leading stride 256. C and D use stride 96. Alpha is 0.5 and beta is 0.25. With fixed grid 2, the pinned host's default full-tile multiplier of one gives `skTiles=min(2*1+3%2,3)=3`. Four K blocks per tile give 12 total blocks and six per workgroup. The header is `[1,0,0x401,2]`. The six static words are `[4,0x40000000,0,6,2,3]`. The source archive's host schedule in `StreamK.cpp` is shared by both rows.

| Output tile | Workgroup 0, interval [0,6) | Workgroup 1, interval [6,12) |
| --- | --- | --- |
| 0 | Compute K blocks 0–3 and store D directly | |
| 1 | Compute K blocks 0–1, wait for and fold the peer's plane, then store D | Compute K blocks 2–3, write the peer plane and set ready flag 1 |
| 2 | | Compute K blocks 0–3 and store D directly |

Only workgroup 1 writes workspace, starting at `AddressWS + 4096`. It stores FP32 slot `128 * component + workitem` and publishes the flag at `AddressFlags + 4`. The oracle gives each tile distinct markers and checks all 3,072 FP16 D cells, all 1,024 peer FP32 slots, the untouched owner plane and flag, the cleared flag for workgroup 1, and adjacent guards. Native replay

This is a forced-row replay with the pinned host's valid packing. The catalog's single exact selection for row 246 is M32, N32, batch4096, K192. In that 4,096-tile case, fixed grid 3 assigns four tiles to the Stream-K interval and leaves 4,092 tiles for the data-parallel interval. The bounded single-batch witness carries its own explicit named profile and leaves YAML catalog admission closed.

## LLVM checks

With device LTO off and on, both linked candidates match the 41 ordered argument records in the pinned writer's 216-byte v3 packet. Both use wave32, workgroup size 128, 94 vector registers and 64 scalar registers with zero static LDS and scratch. Each mode repeats assembly, ELF object and HSACO byte for byte. The independent CPU oracle matches the pinned and LLVM D and workspace values in each mode. The malformed schedule exits before reading an operand or writing D, workspace or flags. All eight prior named StaticGrid images and 24 control assemblies stay byte-identical in each mode. The focused CTest suite passed 21/21 per mode. Verification log · Snapshot hashes · CTest, LTO off · CTest, LTO on

## Reproduction

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-mixed-whole-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_mixed_whole_kk \
  --gfx1250-static-row246-mixed-whole
```

The `--gfx1250-static-row246-mixed-whole-reject` fixture sends one iteration per workgroup in place of six and leaves all data and workspace addresses unmapped. The comparison script checks repeat assembly, ELF and HSACO, linked metadata, the native/modeled output, and earlier assembly bytes.
