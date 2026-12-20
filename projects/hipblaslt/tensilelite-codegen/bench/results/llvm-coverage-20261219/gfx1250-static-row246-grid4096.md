# gfx1250 workspace-limited grid 4,096

The pinned 96-CU host policy selects one whole tile per workgroup below 393,216 bytes of workspace. The exact Equality problem has one 32×32 tile per batch and 4,096 batches. Each workgroup handles three K blocks and writes its own batch directly to D. The named LLVM configuration now accepts that packet using the same StaticGrid whole-tile path as grid two.

## Launch and verification

The [default grid calculation](gfx1250-static-row246-grid96.md) explains why the host skips the DP prefix for the workspace-limited launch. The pinned writer passes all 4,194,304 FP16 values and output guards. The simulator leaves workspace and flags unmapped.

| Field | Value |
| --- | --- |
| M, N, K, strided batches | 32, 32, 192, 4,096 |
| Header | `[1,0,0x401,4096]` |
| Stream-K words | `[3,0xaaaaaaab,1,3,4096,4096]` |
| Workgroup range | Rank `r` owns flat blocks `[3*r,3*r+3)` and batch `r` |
| Peer memory | `AddressWS=0`, no peer planes, no flag accesses |
| Mode marker | Nonzero `AddressFlags` for the native tree-launch ABI |

The sole traversal change allows the count of Stream-K batches to equal the total batch count. The shared loop starts directly in the Stream-K interval when its data-parallel prefix is empty. The existing no-peer branch emits the WMMA reduction and the ordinary output path, and the presence of a nonzero synchronizer remains part of the packet guard.

The native null-marker control takes the parallel-reduction route and makes a four-byte store outside the uploaded buffers at `0x2c00a000`. The control uses the same shape, grid, and null workspace.

## Reproduction

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-grid4096-batched-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 /path/to/replay /path/to/gfx1250-profile.json \
  candidate.hsaco tensilelite_stream_k_static_wmma_grid4096_batched_kk \
  --gfx1250-row246-equality-no-workspace
```

The `--gfx1250-row246-equality-no-workspace-reject-null-synchronizer` check uses a null mode marker and leaves every data address unmapped. Automatic YAML catalog admission remains closed.

Both LLVM device-LTO modes match the native 41 ordered launch arguments, including the 216-byte packet, wave32 and 128-thread limit. Assembly, ELF and HSACO repeat exactly within each mode. The replay matches all 4,194,304 FP16 values and guards without mapping either peer buffer. The empty-marker control rejects before any data access. The generated code has no device-scope peer synchronization. Both linked profiles use 90 vector and 46 scalar registers. The grid-96 output and all 35 other earlier assemblies stay byte-identical in each mode. The focused CTest suite passes 29/29 per mode. [Assembly holdouts](gfx1250-static-row246-grid4096-holdouts.tsv)
