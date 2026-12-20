# gfx1250 StaticGrid row 246 with a ragged second tile

The pinned row 246 writer produces the expected D and peer workspace when workgroup 1 finishes tile 0 and then owns tile 1. The LLVM scratch configuration reuses the row 26 interval cutter and ordered fold together with row 246’s K-contiguous operands and component-major workspace mapping. It adds one named request, `k0-32x32-wmma32-static-cross-tile-kk`, with no new kernel stages.

## Launch contract

The [row 246 single-tile proof](gfx1250-static-row246.md) records the pinned writer and catalog hashes and the 216-byte v3 argument layout. The cross-tile proof uses the same writer HSACO, SHA-256 `870e6eccab357e1f05d99f5c2a8b75c19d8176565c755951962a60af77e50812`.

- M is 64 for two full tiles or 49 for a second tile with 17 valid rows. N is 32, K is 256, and there is one batch. A and B strides are 256, C and D strides are M, alpha is 0.5, and beta is 0.25.
- Three workgroups use header `[1,0,0x401,3]` and schedule words `[4,0x40000000,0,2,3,2]`. Their intervals are `[0,3)`, `[3,6)`, and `[6,8)`. Workgroup 1 publishes the fourth K block of tile 0 and begins tile 1. Workgroup 2 publishes the final two blocks of tile 1.
- Within each 4,096-byte peer plane, slot `128*component+workitem` stores one FP32 scalar. The fixture derives row and column from the slot using the native writer mapping, then checks both peer planes, zero values for invalid rows even with nonzero A padding, the untouched owner plane and flag, the cleared peer flags, and adjacent guards.

The full-tile native replay checks 2,048 FP16 D cells, and the ragged native replay checks 1,568. Each checks all 2,048 FP32 slots published by the two peers. The malformed-schedule replay leaves matrix, workspace, and flag addresses unmapped to prove the generated kernel exits before data access. This slice covers one exact two-tile schedule and leaves YAML admission closed.

Both LTO modes match the writer’s 41 launch records, 216 argument bytes, wave32 and workgroup size 128. Each mode repeated assembly, ELF object, and linked HSACO byte for byte. All six prior named StaticGrid outputs and 24 additional assembly holdouts stayed byte-identical in both modes. The focused CTests passed 17/17 in both modes. Both new objects have zero static LDS and scratch, use 94 vector registers and 73 scalar registers, and have independent HSACO hashes. [Snapshot hashes](gfx1250-static-row246-cross-holdouts.tsv)

## Reproduction

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-cross-tile-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_cross_tile_kk \
  --gfx1250-static-row246-cross-tile-edge
```
