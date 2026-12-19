# gfx90a K0 with FP32 split workspace and narrow output

The same LLVM K0 builders produced two split-K kernels that write FP32 partial sums and use the original TensileLite converter to write FP16 or BF16 output. The original writer’s GEMM and LLVM’s GEMM passed the same four buffer-checked CPU emulation cases for each format. GPU runtime performance remains open.

| Catalog solution | A/B and C/D | Tile and workgroup | Split policy | LLVM build modes |
| --- | --- | --- | --- | --- |
| gfx90a HHS 15 | FP16 | 32 × 32, 256 workitems | Two FP32 buffers, DepthU 64, PGR 2 | Device LTO off and on |
| gfx90a BBS 21 | BF16 | 32 × 32, 256 workitems | Two FP32 buffers, DepthU 64, PGR 2 | Device LTO off and on |

Each comparison checks 16,900 FP32 slots across two planes and 10,228 final D slots, including padding. It checks interleaved and coalesced split traversal, an empty split, a K tail, and an aligned workload. It checks the final D remains untouched until conversion and that conversion preserves workspace contents. A deliberately shifted workspace pointer writes into a guard and fails the expected plane comparison.

## What LLVM and the original converter do

The LLVM builder reuses the existing traversal and FP32 workspace store for a two-way strided split. The application declares the element types of the four matrix pointers when it selects this option. A/B/C/D carry the catalog’s FP16 or BF16 metadata while their addresses retain the same offsets and widths as the original writer’s version-3 launch packet. All 33 argument records match exactly. LLVM and the original writer choose different SGPR preload allocations on gfx90a. Both consume the same host packet in the replay.

The original conversion helper reads the two FP32 workspace planes and applies alpha and beta before writing narrow D. The tested helper symbols are `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1` and `Cijk_SB_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1`. For all three available conversion widths, the linked ELF declares the same five user fields at offset/size pairs `0/104, 104/4, 108/4, 112/8, 120/8`. Its 384-byte total segment includes hidden dispatch fields. The numerical comparison uses the width-1 converter, null bias and scale pointers, and no activation.

## Reproduce the linked comparison

The [receipt](gfx90a-k0-narrow-split.tsv) names and hashes both catalog inputs at ROCm libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Replay the writer at `72b46468583fbf282b8b207e756133547aefc3ad`. Keep the recorded solution, YAML defaults, and problem type, and remove the unselected solutions and tuning-table entries. Use the writer’s `codegen_harness.emit_kernels_from_logic(..., canonical=False, limit=1)` for the original GEMM and `generateKernelHelperObjects` followed by `writeHelpers` for original converter source.

Use AMD clang 22 `roc-7.2.4` revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e` with its matching device bitcode. Compile and unbundle the writer helpers with the toolchain’s `amdclang++ --offload-arch=gfx90a --offload-device-only --rocm-device-lib-path=PATH -c` and `clang-offload-bundler -type=o -unbundle -targets=hipv4-amdgcn-amd-amdhsa--gfx90a`. Inspect the result with `llvm-readobj --notes`. A device compile with `-nogpulib` left `__ockl_get_global_id` unresolved. Assembling the writer helpers’ entire textual assembly also failed to resolve named-barrier resource expressions. The device compiler with its matching bitcode compiled the unmodified helpers directly.

Build `generator-llvm-ordinary` with the ordinary LLVM path and LDS pilot enabled, then run this command twice for each build configuration and precision.

```sh
generator-llvm-ordinary --emit-config k0 --target gfx90a --output kernel.s \
  --prefetch 2 --operand-layout b-k --cd-format f16 --depth-u 64 \
  --narrow-split-workspace 2
```

For BF16 use `--cd-format bf16 --ab-format bf16`. Assemble with `llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj`, link with `ld.lld -shared`, and compare the two runs byte for byte at all three stages. Verify the linked ABI against the original writer’s corresponding executable.

Run `gfx1250_gemm_replay PROFILE IMAGE SYMBOL --gfx90a-narrow-split f16 f16 CONVERTER_IMAGE` with `TL_ROCJITSU_CHECK_BUFFERS=1` using the functional gfx90a profile. Repeat for the original writer and use `bf16 bf16` for the BF16 case. The original and LLVM replay logs match on each device LTO build. The generator also rejected a PGR 1 request without publishing any assembly. The regular FP32 and direct narrow paths matched all 18 existing gfx90a, gfx942, and gfx950 K0/K1 assemblies in both device LTO builds.
