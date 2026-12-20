# gfx1250 row 246 with two whole Stream-K batches

The pinned writer completes the exact 4,096-batch Equality shape on fixed grid two without accessing either peer buffer. The LLVM profile reuses the grid-three batch traversal, WMMA and output builders. It omits the peer fold at generation time because both Stream-K intervals cover whole tiles.

## Native contract

The [grid-three report](gfx1250-static-row246-equality.md) pins the writer and catalog, and specifies the 216-byte v3 record and compact tensor strides. Grid two changes the universal header to `[1,0,0x401,2]` and scheduling words to `[3,0xaaaaaaab,1,3,2,2]`. The pinned host keeps fixed grid two and requires zero partial-workspace bytes because the grid divides all 4,096 output tiles.

Each rank handles `rank + 2*j`, for `j=0…2046`, across the 4,094 data-parallel batches. Rank zero then owns all three K blocks of batch 4094, and rank one owns all three blocks of batch 4095. Every batch writes D directly.

The native replay passes all 4,194,304 FP16 outputs with `AddressWS=0` and a nonzero `AddressFlags` marker. The harness leaves both peer memory ranges unmapped and checks the output guards. The synchronizer field is still part of the launch contract. The pinned writer interprets a zero value as a parallel-reduction launch. The null-synchronizer native control issues a four-byte store to unmapped address `0x25001000` before completing.

## Verification

Both device LTO modes match the pinned writer's 41 ordered argument fields, 216-byte packet, wave32 and 128-thread workgroup. Assembly, relocatable ELF and linked HSACO repeat exactly within each mode. The grid-two CPU replay matches every native result and all guards without accessing either peer buffer. The separate negative runs with all data addresses unmapped. Both code objects have 90 VGPRs and 47 SGPRs. The grid-three output and 33 other earlier assemblies remain byte-identical in each LTO mode. The focused CTest suite passes 25/25 per mode. [Assembly holdouts](gfx1250-static-row246-grid2-holdouts.tsv)

## LLVM profile

`k0-32x32-wmma32-static-whole-batched-kk` validates the same fixed-grid-two shape, three K blocks per tile, the no-split schedule, identity mapping, and compact strided batches. Its ABI retains the nonzero synchronizer mode marker. The code needs no memory at that pointer, ignores the workspace pointer, and emits no peer workspace accesses or device-scope synchronization. The null-synchronizer negative leaves every data address unmapped and checks that the LLVM kernel rejects the packet before data access. YAML admission stays closed.

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-whole-batched-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_whole_batched_kk \
  --gfx1250-row246-equality-grid2-unmapped
```
