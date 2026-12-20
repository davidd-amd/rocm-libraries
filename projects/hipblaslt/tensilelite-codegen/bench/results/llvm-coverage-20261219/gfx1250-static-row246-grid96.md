# Default gfx1250 row 246 launch

Pinned Origami selects grid 96 on the 96-CU gfx1250 part when the caller
supplies at least 393,216 bytes of workspace. It selects grid 4,096
below that threshold. Both native CPU replays match all 4,194,304 FP16
outputs for the exact M32 × N32 × K192, 4,096-batch catalog point.
[Pinned writer and launch layout](gfx1250-static-row246-equality.md)

| Workspace | Grid | Whole batches before Stream-K | Stream-K batches | Written FP32 slots |
| --- | ---: | ---: | ---: | ---: |
| 393,216 B | 96 | 3,936 | 160 | 65,536 |
| 0 B | 4,096 | 0 | 4,096 | 0 |

The host uses Origami's K-split-aware policy with identity workgroup
and XCC mapping. The grid-96 packet has header `[1,0,0x401,96]` and
schedule words `[3,0xaaaaaaab,1,5,96,160]`. Rank `r` visits whole
batches `r+96*j` for `j=0…40`, then handles relative K-block interval
`[5*r,5*r+5)` starting at batch 3936. The 64 producers write their
rank's component-major plane. The other 32 planes keep their sentinels.
Every consumed flag returns to zero. [All rank intervals](gfx1250-static-row246-grid96-intervals.tsv)

The StaticGrid configuration supplies the workgroup count. Existing IR
builders advance the cursor, compute strided batch addresses, accumulate
with WMMA and write the whole or folded tile. Both builds match all native
outputs, workspace and 41 argument fields. A malformed compact batch
stride exits with data addresses unmapped. Repeat assembly, object and
HSACO match exactly. [35 earlier assemblies checked per mode](gfx1250-static-row246-grid96-holdouts.tsv)

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-grid96-batched-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE candidate.hsaco \
  tensilelite_stream_k_static_wmma_grid96_batched_kk --gfx1250-row246-equality-default-96
```

Run both device LTO builds. This profile uses the proved
workspace-sufficient packet. Automatic catalog admission stays closed.
GPU timing is pending.
