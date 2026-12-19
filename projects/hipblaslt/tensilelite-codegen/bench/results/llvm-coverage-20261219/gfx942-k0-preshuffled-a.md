# gfx942 FP16 preshuffled A proof

A real gfx942 solution and the LLVM generator both computed 4,147 GEMM results and preserved 799 D padding slots when A used hipBLASLt’s `COL16_4R8` order. The same-sized ordinary A allocation produced a numerical mismatch in each kernel. The checks ran in functional rocJitsu on the CPU.

| Catalog cohort | Rows | Scope |
| --- | ---: | --- |
| A swizzled, FP16 C/D | 185 | Same storage order. Other shapes, precisions, and split policies need their own integrated checks. |
| A swizzled, FP32 C/D | 16 | HSS grid row 0 proven here |
| B swizzled, FP16 C/D | 4 | Dynamic GSU and 128 × 64 MFMA16 geometry |
| B swizzled, FP32 C/D | 3 | Dynamic GSU and 128 × 64 MFMA16 geometry |

## How the host and generator agree on addresses

The host packs each FP16 matrix batch into 16 free-coordinate columns by 32 reduction rows, divided into four 8-row chunks. It pads the number of free coordinates to 16 and K to 32, then uses the provided batch stride to find the next matrix. The original host staging requires the batch stride to cover a padded matrix. HipBLASLt describes the public order as `HIPBLASLT_ORDER_COL16_4R8` in `library/include/hipblaslt/hipblaslt.h`. TensileLite implements packing in `tensilelite/client/include/SwizzleStaging.hpp`.

The LLVM generator converts a free coordinate and K coordinate into an element offset within their batch.

```text
floor(free / 16) * 16 * padded_K +
floor(K / 8) * 8 * 16 +
(free modulo 16) * 8 +
(K modulo 8)
```

The existing LDS staging code uses this offset for A and still computes B's ordinary K-contiguous address. The same offset calculation can serve B when its free coordinate is a matrix column. The numerical test prepares host data independently by visiting blocks in the order documented by the host. The ordinary-input check holds the storage size, batch stride, K values, and D buffers fixed while changing only A's arrangement.

## What passed

The [receipt](gfx942-k0-preshuffled-a.tsv) pins the exact solution and original and generated objects. The selected HSS solution has a 32 × 16 macro tile, a 128-thread workgroup, wave64, MFMA 16 × 16 × 16, DepthU 64, PGR 2 and GSU 1. Both device LTO modes matched all 33 argument metadata records and the version-3 176-byte launch packet. Each mode produced identical assembly, object, and linked image bytes across two runs. Existing default gfx942 K0 and K1 assembly stayed byte-identical in both modes.

The four cases cover an aligned tile, a four-tile grid, two batches with a padded stride and a K tail, and a short K tail. The complete numerical and padding logs match between the original writer and each LLVM build. The enabled path accepts a strided GSU 1 launch. GPU runtime remains unmeasured.

The explored B-swizzled HSS row 1 (catalog SHA-256 `303b39e404cd75b598792c83481c1a60e79478286d7ca4506051f23972208beb`) uses `MultipleBufferSingleKernel` and dynamic GSU. Its v3 packet uses 192 bytes, with `dstD` at 140, `Synchronizer` at 148 and `GSUSync` at 156. Its separate host synchronization contract and shifted batch offsets need independent validation before admitting that row. Catalog admission needs separate YAML mapping checks.

## Reproduce the comparison

Use the matching ROCm 7.2.4 LLVM toolchain and the functional gfx942 rocJitsu profile. Preserve the pinned catalog problem type and defaults when selecting the single recorded solution for the old writer. Emit its assembly with `codegen_harness.emit_kernels_from_logic(..., canonical=False, limit=1)` from writer revision `72b46468583fbf282b8b207e756133547aefc3ad`.

```sh
generator-llvm-ordinary --emit-config k0-32x16-mfma16-preshuffled-a \
  --target gfx942 --output kernel.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj kernel.s -o kernel.o
ld.lld -shared kernel.o -o kernel.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE kernel.hsaco SYMBOL --gfx942-preshuffled-a
```

Run the same replay with the original executable and its own symbol. Compare both replay logs and inspect the linked AMDGPU notes with `llvm-readobj --notes`.
