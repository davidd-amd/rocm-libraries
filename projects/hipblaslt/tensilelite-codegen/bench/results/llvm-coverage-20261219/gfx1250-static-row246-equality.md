# Exact gfx1250 Equality row 246

The named LLVM generator matches native row 246 at its Equality catalog
point, M32 × N32 × K192 with 4,096 strided batches and fixed grid 3.
Both LTO builds pass bounds-checked CPU replay.

| Coverage | Fixed grid 3 | Fixed grid 2 native control |
| --- | ---: | ---: |
| Whole data-parallel batches before Stream-K | 4,092 | 4,094 |
| Stream-K batches | 4 | 2 |
| FP32 workspace values written | 2,048 | 0 |
| Exact FP16 output values checked | 4,194,304 | 4,194,304 |

## Schedule

The pinned source is ROCm Libraries revision
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`, gfx1250 Equality HHS
row 246, UID `0uZr0wPdj0Ok`. [Pinned writer and capture](gfx1250-static-row246.md)

The host uses identity mappings and the fixed grid override with the
default full-tile multiplier of one. Grid 3 gives each rank four of
the last twelve DepthU64 blocks. The first 4,092 batches advance by
grid stride. The record carries `[3,0xaaaaaaab,1,4,3,4]` for K blocks
per tile, divide multiplier, divide shift, base iterations per workgroup,
grid and Stream-K tiles.

The same flat cursor advances through the whole batches and continues
through each rank's Stream-K interval. The shared traversal supplies
the strided batch addresses for A, B, C and D. Whole tiles call the
shared WMMA and output code. Split tiles publish and fold through the
same component-major workspace layout.

The CPU fixture encodes distinct batch digits to catch incorrect
addressing. It checks flags, guards and all 41 native argument records
in the 216-byte packet. A bad batch stride must return before any
unmapped matrix or workspace access. Each LTO build repeats exactly
through assembly, object and linked image. All 33 previous assemblies
remain exact per mode. [Assembly holdouts](gfx1250-static-row246-equality-holdouts.tsv)

## Reproduce

```sh
generator-llvm-ordinary --emit-config k0-32x32-wmma32-static-mixed-batched-kk \
  --target gfx1250 --output candidate.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj candidate.s -o candidate.o
ld.lld -shared --no-undefined candidate.o -o candidate.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE candidate.hsaco \
  tensilelite_stream_k_static_wmma_mixed_batched_kk --gfx1250-row246-equality-grid3
```

Run both LTO builds. The long fixture has its own simulator tick budget.
The LLVM request uses the proved grid 3 packet and leaves YAML admission
closed. GPU timing is pending.
