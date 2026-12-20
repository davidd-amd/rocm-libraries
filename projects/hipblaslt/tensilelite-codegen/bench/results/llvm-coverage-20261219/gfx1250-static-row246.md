# gfx1250 StaticGrid row 246 with both operands contiguous in K

The same LLVM StaticGrid scheduler, WMMA reduction, flag protocol, ordered FP32 fold and HHS output path work for a second pinned production row. Row 246 changes the tile from 64×32 to 32×32, puts A and B contiguous in K, and stores partials as eight arrays of 128 floats. The scratch candidate adds one named request and leaves YAML admission closed.

## Pinned reference

- Original writer and host commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.
- Catalog `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx1250/gfx1250_96cu/Equality/gfx1250_Cijk_Alik_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml`, solution 246, UID `0uZr0wPdj0Ok`. Whole catalog SHA-256 `fa2b49a14d4dd8e91f674eb8d21e01c92ddaad7d5c48784891b98b39bfcc86c9`.
- `TileProcessingStrategy: StreamK` with default `WorkAssignment: StaticGrid`, loop argument version 0, `GlobalSplitU=0`, non-atomic `PartialsBuffer` with ordered peer fold. `WorkGroup=[32,4,1]`, `MIWaveGroup=[2,2]`, `MIWaveTile=[1,1]`, WMMA `[16,16,32,1]`, wave32, four waves per workgroup. `DepthU=64`, `PrefetchGlobalRead=2`, `SourceSwap=true`, scalar A/B and output widths, `StaggerU=0`, `WorkGroupMapping=0`, `WorkGroupMappingXCC=-1`. FP16 A/B/C/D and FP32 accumulation.
- The pinned ROCm 7.2.4 assembler accepts the low-half operations after removing 193 explicit low-half operand suffixes in a separate copy of the native assembly. The original is retained. The tested FP16 results include those conversions.
- SHA-256 raw assembly `76f6cca58c54f08a082b147300bc107845865c1e9c1829868af87c6e3bbfa616`; normalized assembly `9ff332cbf93183933175c19b5cae0c460101879cdec91ea8fbf40d8d4577ab66`; linked native HSACO `870e6eccab357e1f05d99f5c2a8b75c19d8176565c755951962a60af77e50812`.

## What the check covers

The launch uses M=N=32, K=256, one batch, A/B strides 256, C/D strides 32, alpha 0.5 and beta 0.25. Two workgroups receive block intervals [0,2) and [2,4) in the one output tile. The header is `[1,0,0x401,2]`, and the six schedule words at bytes 72–95 are `[4,0x40000000,0,2,2,1]`. This is the same schedule as the row 26 grid-two case.

Each workspace plane is 4,096 bytes. In the writer, lane-to-element mapping appears near output coordinates and partial stores. For FP32 workspace slot `s`, let `serial=s%128`, `component=s/128`, `wave=serial/32`, and `lane=serial%32`, using integer division. The output row is `16*(wave%2)+lane%16` and the column is `16*(wave/2)+8*(lane/16)+component`. LLVM emits the typed `component_planes` indexing within the shared load/store/fold primitive. The CPU fixture derives expected markers independently from the inverse formula and checks every slot, including guards. It also checks the inactive owner plane and flag remain at their sentinels, the peer flag resets, and every D element matches the independent FP16 oracle.

For both device LTO modes, candidate and pinned writer match the 216-byte v3 packet, all 41 ordered argument records, alignment 8, wave32 and 128-thread limit. Repeated LLVM emissions give identical assembly, ELF object and HSACO within each mode. For both variants, rocJitsu reports the exact same 1,024 D cells and 1,024 peer workspace markers as native. A malformed schedule with `SKItersPerWG=3` finishes with matrix/workspace/flag addresses unmapped. All 26 earlier gfx1250 assemblies and three gfx950 Stream-K controls match their previous bytes within each mode. The focused CTest suite passed 15/15 with LTO off and 15/15 with LTO on.

| Image | LDS per group | Vector registers | Scalar registers |
| --- | ---: | ---: | ---: |
| Pinned writer | 25,088 B | 61 | 90 |
| LLVM, device LTO off | 0 B | 85 | 48 |
| LLVM, device LTO on | 0 B | 98 | 44 |

All three objects report zero private segment and zero spills. The original descriptor preloads 30 dwords at offset zero and the candidate loads the same launch record itself. These are code-object observations. GPU timing and catalog-wide launch support are outside the proof.

## Reproduce the named slice

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-pair-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_pair_kk --gfx1250-static-row246
```

Run `ctest -R '^llvm-k0-gfx1250-static-pair-kk'` to check the assembly and replay the fixture. The named request leaves catalog admission closed.
