# gfx1250 row 246 with independent and combined K and N tails

The pinned writer matches the independent CPU oracle with a K tail, an N tail, and both together in the same two-tile StaticGrid schedule. The LLVM named request reuses the row 26 extent checks and tail handling with row 246’s K-contiguous operands and component-major workspace. The launch ABI and peer protocol stay the same.

## Exact cases

The [row 246 pinned capture](gfx1250-static-row246.md) identifies catalog solution 246, writer commit, raw and normalized assembly hashes, and all 41 argument records. The [cross-tile proof](gfx1250-static-row246-cross.md) establishes three workgroup intervals `[0,3)`, `[3,6)`, and `[6,8)` over two output tiles. Both A and B have physical leading stride 256. D and C have stride M, logical M is 64, alpha is 0.5, and beta is 0.25.

| Logical N × K | Exact FP16 D cells | Exact FP32 peer slots | Expected zero peer slots |
| --- | ---: | ---: | ---: |
| 32 × 256 | 2,048 | 2,048 | 0 |
| 32 × 209 | 2,048 | 2,048 | 480 |
| 29 × 256 | 1,856 | 2,048 | 192 |
| 29 × 209 | 1,856 | 2,048 | 627 |

Both A and B have nonzero reduction padding for K209, and B has nonzero padding in columns 29–31 for N29. The K209 final block contains 17 logical reduction elements. On the plane for workgroup 1’s final-block contribution to tile 0, 15 rows of markers fall outside K and must produce zero. Both peer planes must store zero for columns beyond N. The fixture checks the component-major slot mapping, the invalid entries, the nonzero workgroup 2 contribution from earlier K blocks, and the untouched owner plane and flag. It also checks reset peer flags and adjacent guards. Counts include every element of each 4,096-byte peer plane.

The named request accepts exactly the four tested N/K pairs with M64 and the existing 216-byte v3 packet and grid3 launch. The ragged M49 case belongs to the existing cross-tile request. YAML admission remains closed.

## LLVM checks

With device LTO off and on, both linked objects match the native writer’s 41 ordered launch fields, 216-byte argument record, 8-byte alignment, wave32, and maximum of 128 work-items. Repeat assembly, relocatable ELF and linked HSACO match byte for byte within each mode. The four LLVM replays reproduce native D, per-slot workspace values, flags and guards. All 28 earlier gfx1250 and three gfx950 assembly outputs match before and after in both modes. The focused CTest suite passed 19/19 in each mode. [Snapshot hashes](gfx1250-static-row246-tails-holdouts.tsv)

## Reproduction

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-cross-tile-tails-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_cross_tile_tails_kk \
  --gfx1250-static-row246-cross-tile-kn-tail
```

Replay suffixes `-k-tail`, `-n-tail`, and `-kn-tail` select the three respective dimensions. The `-kn-tail-reject` fixture corrupts the scheduling word and leaves matrix, workspace, and flag addresses unmapped.
