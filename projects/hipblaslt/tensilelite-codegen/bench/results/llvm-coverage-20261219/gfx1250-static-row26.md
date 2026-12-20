# gfx1250 row 26 through the shared LLVM generator

The standalone generator can emit the bounded gfx1250 HHS StaticGrid pair. Both device-LTO modes match the pinned native replay and the independent CPU reference for all 2,048 FP16 D cells and all 2,048 individual FP32 workspace slots. The owner plane and sentinels stay unchanged, and the ready flag returns to zero. The LLVM candidate also rejects an inconsistent schedule without touching the deliberately unmapped matrix, workspace or flag addresses.

| Check | Device LTO off | Device LTO on |
| --- | ---: | ---: |
| Ordered v3 kernarg metadata equals the native writer | 41 of 41 fields | 41 of 41 fields |
| Wave size / launch workgroup / kernarg bytes | 32 / 128 / 216 | 32 / 128 / 216 |
| Repeated assembly, object and linked image | Identical | Identical |
| Existing gfx1250 assembly snapshots preserved | 18 | 18 |
| Existing gfx950 tree-pair assembly preserved | Yes | Yes |
| New CTest assembly and rocJitsu checks | 2 passed | 2 passed |

## Build and replay

```sh
generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-pair \
  --target gfx1250 --output row26.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row26.s -o row26.o
ld.lld -shared --no-undefined row26.o -o row26.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE row26.hsaco \
  tensilelite_stream_k_static_wmma_pair --gfx1250-static-row26
```

`--gfx1250-static-row26-reject` runs the same packet with `SKItersPerWG` changed from 2 to 3. The test keeps only the kernarg allocation mapped, so the dispatch must finish without requesting any matrix, flag or partial buffer. `ctest -R '^llvm-k0-gfx1250-static-pair'` runs the new assembly integration check and the bounds-checked replay when the configured gfx1250 rocJitsu runner is supplied.

The source is HHS solution 26, UID `0uZr0wJDoYJC`, in
`gfx1250/gfx1250_96cu/Equality/gfx1250_Cijk_Ailk_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml`
at ROCm Libraries revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.
The catalog SHA-256 is
`f89e07dd4778c2b8ae534165def6e39af8ff47ec0491ebe6859844b7a049b567`.
Capture the pinned writer assembly before normalizing the 193 explicit
low-half operand suffixes. The pinned gfx1250 assembler accepts their
suffix-free e32 spellings, which select the low half. The reference retains
the order and operands of all instructions and all descriptor bytes.

Both implementations use the same packet and independent scalar oracle
for M64/N32/K256, one batch, FP16 A/B/C/D and FP32 accumulation. A is
contiguous in M and B in K. The host uses PGR2, identity mapping and
two workgroups with DepthU64 ranges `[0,2)` and `[2,4)`. The kernel
rejects unsupported shapes and active fused output fields. Catalog
intake and host selection are outside this named profile.

## What was reused

- The named request uses the existing 64×32 WMMA geometry and shared launch layout for the v3 216-byte Stream-K record. The layout now derives the native FP16 tags for C, D and `AddressFlags` from the configured output type. The flag itself still uses 32-bit device-scope loads and stores.
- The same tree-pair admission and traversal logic assigns `[0,2)` and `[2,4)` in DepthU64 blocks, using the existing contiguous split plan. The existing WMMA prefetch builder computes the two row fragments with two waves in each direction. The old pair kernel still emits its original 64-lane instructions byte for byte.
- The same producer/poll/fold/reset builder publishes with a release, waits with an acquire and clears the consumed flag after all wave readers finish. An i32 ballot selects the full wave on gfx1250. The workspace builder translates the WMMA result coordinates to the native lane/register offsets and reuses the existing load, add and store emission.

## Native and LLVM resource declarations

| ELF field | Pinned native | LLVM LTO off | LLVM LTO on |
| --- | ---: | ---: | ---: |
| Kernarg preload dwords | 30 | 0 | 0 |
| LDS bytes | 29,952 | 0 | 0 |
| Reported VGPR count | 137 | 146 | 146 |
| Reported SGPR count | 90 | 48 | 44 |
| Scratch bytes | 0 | 0 | 0 |

LLVM uses the existing register-staging WMMA path. The pinned native uses TDM and LDS. These resource declarations do not determine GPU runtime. This slice covers the aligned two-workgroup contract. General catalog admission still needs ragged static partitions, mixed whole and partial tiles, tails, active epilogues, and applicable host selection checks.

## Image hashes

| Image | SHA-256 |
| --- | --- |
| Exact native assembly | `74776f64e102ab3a126303b6ea9e44860fdf89c3f79bab516f0ebf05705e13c1` |
| Normalized native assembly | `7d9fb01e9069cd6c6da36764a246c2c1ae510a87cd33baf5a493090a06796032` |
| Normalized writer HSACO | `e8de52f7b9515c6f90901c82a8dbdb339af33b5e1cbbc0ae7acd287804bf9f77` |
| LLVM, LTO off HSACO | `03b9ef107f7895ad322ae7c006b30015dc81b77c7277748b46b56fce7252000a` |
| LLVM, LTO on HSACO | `06704eefa5a49da8df612a6812b81401054f57119254069c390511de808109ca` |
