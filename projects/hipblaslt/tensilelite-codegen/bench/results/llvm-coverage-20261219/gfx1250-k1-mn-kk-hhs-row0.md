# gfx1250 256×128 HHS grouped catalog reuse

M/N and K/K use the same four-wave LLVM Tensor DMA kernel builder as K/N and M/K. The typed request changes the A/B storage axes and retains FP16 C/D with an FP32 accumulator. Both pinned HHS rows supply alpha in the host packet. The K/K HSS device-alpha experimental mode is a separate request.

| Layout | Pinned writer row UID | Named LLVM request | Optional CTest native image |
|---|---|---|---|
| M/N | `0uU7R8GbxpjA` | `k1-gfx1250-gridbased-mn-256x128-hhs` | `TL_GFX1250_K1_MN_HHS_ROW0_NATIVE` |
| K/K | `0uU7R9Ctvxac` | `k1-gfx1250-gridbased-kk-256x128-hhs` | `TL_GFX1250_K1_KK_HHS_ROW0_NATIVE` |

The native sources are pinned at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. [Native hashes and CPU results](gfx1250-k1-mn-kk-hhs-row0-native.tsv) The 29 v3 argument records occupy 144 bytes and preserve FP16 C/D. The native fixture uses the same K/N and M/K row-family 128-thread workgroup and mapping word `0x18010008`.

Enable paired 256×128 Tensor DMA and clipping for both. Enable M-contiguous A DMA for M/N and HHS DMA for K/K. Named requests retain the existing no-YAML-admission scope and use PGR2. A misaligned A pitch uses the shared scalar staging fallback.

| Fixture | Purpose | Exact FP16 D + held padding |
|---|---|---:|
| M256×N256×K128 | Two full workgroups with beta-active C | 65,536 + 4,120 |
| M257×N129×K129 | M, N and K clipping with nonzero tile origins | 33,153 + 1,959 |
| Odd A pitch at full geometry | Scalar staging fallback with the original launch contract | 65,536 + 4,120 |
| Three mixed-epilogue records | Bias/scale/activation, host alpha and zero-alpha null matrices | 3,846 + 950 |

Each device LTO build ran the exact original and LLVM image through the same
packed and external records. The tests check FP16 D bits, padding and guards,
and use modeled buffer bases above 4 GiB.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx1250-(mn|kk)-hhs-row0(-rocjitsu)?$'
```

GPU correctness and timing remain unmeasured.

## CPU model and code-object resources

The full fixture issues 1,024 WMMA instructions in every image. LLVM reduces descriptor LDS from 224 KiB to 96 KiB and retains zero private scratch. The CPU model reports 5.4–6.2 times as many wave instructions as the pinned writer.

| Layout | Image | VGPRs | LDS KiB | Modeled wave instructions |
|---|---|---:|---:|---:|
| M/N | Pinned writer | 898 | 224 | 22,252 |
| M/N | LLVM LTO off | 720 | 96 | 120,594 |
| M/N | LLVM LTO on | 705 | 96 | 136,130 |
| K/K | Pinned writer | 898 | 224 | 21,852 |
| K/K | LLVM LTO off | 688 | 96 | 120,132 |
| K/K | LLVM LTO on | 688 | 96 | 135,516 |

The corner fixture issued eight exact Tensor DMA footprints per operand. Across the K-tail and spatial edges, 99,588 FP16 elements were read and 293,628 LDS positions were zero-filled without a model global read. Odd A pitches published neither DMA plane. The receipt records the ELF hashes and modeled WMMA, LDS and global instruction counts. [Code-object and replay statistics](gfx1250-k1-mn-kk-hhs-row0-resources.tsv)

The disabled-option executable rejected all four HHS named modes without creating an assembly file. Both new requests rejected PGR1 in either build. The existing YAML selector rejected both exact source row-0 selections. Each focused CTest also rejects the other layout’s pinned writer image even though both layouts share the same argument metadata. The held K/N and M/K HHS assembly and all four HSS row-0 assemblies remained byte-identical for each LTO mode.

All eight focused CTests passed in each LTO mode. They used the actual generator, fresh assembly and linked images. The independent replay receipt records 16 native and 32 LLVM cases.
