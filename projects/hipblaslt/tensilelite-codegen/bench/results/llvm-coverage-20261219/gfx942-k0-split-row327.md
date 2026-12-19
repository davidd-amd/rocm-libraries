# gfx942 HHS row 327 with two split-K workspace planes

**Row 327 passes CPU replay with device LTO off and on.** The standalone LLVM generator reuses the 96×128 MFMA16, DepthU64 traversal and staging builders and the existing FP32 two-plane store. It consumes the original writer's 33-field, 176-byte v3 launch packet. Both builds reproduce the original's FP32 partial sums and final FP16 D across ten cases.

| Check | Result per linked image |
| --- | --- |
| FP32 workspace | 423,192 values compared with the independent CPU reference before conversion |
| Final FP16 D | 211,596 matrix elements and 15,700 padding slots compared after the original converter |
| Buffers | GEMM preserved final D, conversion preserved the two planes, and both deliberate workspace offsets caused their respective checks to fail |
| Code generation | Two emissions within each LTO build matched at the assembly, object, and linked code object stages |
| Existing catalog output | 192 ordinary and eight grouped assemblies retained their recorded hashes in each LTO build |

The original writer, LLVM LTO-off, and LLVM LTO-on images ran the same bounds-checked cases. The shapes exercise aligned tiles, batched M/N edges, K tails, an empty split, and a long-K case with Y-based stagger settings. The six active epilogue cases exercise nonzero beta, a row scale vector, per-batch FP32 or FP16 bias, and ReLU. This is a standalone CPU replay of the catalog-default split and mapping settings. Hardware correctness and performance are unmeasured.

| Linked GEMM | LDS bytes | VGPR metadata count | Scratch bytes |
| --- | ---: | ---: | ---: |
| Original writer | 32,768 | 146 | 0 |
| LLVM device LTO off | 64,256 | 473 | 0 |
| LLVM device LTO on | 64,256 | 409 | 0 |

## Converter selected by the host

The host rounds the active split count up to a power of two and caps it at `globalSplitUPGR`. Row 327 defaults to two splits, so at the pinned build's cap of 16 the host requests `PostGSU2`. It passes the two FP32 workspace planes with packed column and batch strides of M and M×N. The converter applies the epilogue and writes FP16 D using D's own strides. [Host split and name rule](https://github.com/ROCm/rocm-libraries/blob/e5f73a02845b4d3458fb4cf7c590de2e0357948c/projects/hipblaslt/tensilelite/src/ContractionSolution.cpp#L4746) · [Host workspace strides](https://github.com/ROCm/rocm-libraries/blob/e5f73a02845b4d3458fb4cf7c590de2e0357948c/projects/hipblaslt/tensilelite/src/ContractionSolution.cpp#L4230)

| Host shape for FP16 input | Width suffix exercised |
| --- | --- |
| M×N×batch ≤ 2048, or M odd | `VW1` |
| M×N×batch > 2048 and M divisible by 2 but not 4 | `VW2` |
| M×N×batch > 2048 and M divisible by 4 | `VW4` |

The replay dispatches `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW{1,2,4}` for FP32 bias and the corresponding `BiasH` names for FP16. Each converter declares 128 explicit argument bytes followed by hidden launch fields in a 384-byte segment. The original and LLVM GEMMs use packed words `0x22040002` for split count and stagger, and `0x00200001` for workgroup mapping. [Host width and grid rules](https://github.com/ROCm/rocm-libraries/blob/e5f73a02845b4d3458fb4cf7c590de2e0357948c/projects/hipblaslt/tensilelite/src/ContractionSolution.cpp#L4336) · [Host bias type](https://github.com/ROCm/rocm-libraries/blob/e5f73a02845b4d3458fb4cf7c590de2e0357948c/projects/hipblaslt/tensilelite/src/ContractionSolution.cpp#L4638)

## Repeat the comparison

Use the `Aquavanjaram` Equality `aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml` catalog from ROCm libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. [Artifact hashes](gfx942-k0-split-row327.tsv)

Build `generator-llvm-ordinary` with `TL_ENABLE_LLVM_ORDINARY=ON`, `TL_ENABLE_LLVM_LDS_PILOT=ON`, and `TL_ENABLE_LLVM_K0_WIDE_STAGING=ON`. Use separate CMake build directories for `TL_ENABLE_LLVM_LTO=OFF` and `ON`. The verified device compiler is AMD Clang 22 from ROCm 7.2.4, revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, with host Clang 20.1.2. For each build, set `build`, `catalog`, `llvm_bin`, and an empty output directory `out`.

```sh
for run in first repeat; do
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$out/$run.s" --solution-index 327 --narrow-split-workspace 2
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 \
    -filetype=obj "$out/$run.s" -o "$out/$run.o"
  "$llvm_bin/ld.lld" -shared "$out/$run.o" -o "$out/$run.hsaco"
done
for ext in s o hsaco; do cmp "$out/first.$ext" "$out/repeat.$ext"; done
```

For the original GEMM, use writer commit `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa from `507324fffa540b53e9e2d4da45ddce57742c5417`. Keep row 327 and its YAML defaults and problem type. Generate it with `codegen_harness.emit_kernels_from_logic(..., canonical=False, limit=1)`, then assemble and link it for gfx942.

Rebuild the converter from the same writer source and solution using `generateKernelHelperObjects` and `writeHelpers`. Set `GlobalSplitUPGR=2` in that isolated writer run to emit the host-requested specializations. Compile the generated `Kernels.cpp` with the pinned `amdclang++`, matching device bitcode and writer includes, as shown below. The comparison uses this pinned-source converter.

```sh
cuid=$(sha256sum Kernels.cpp | cut -c1-16)
"$llvm_bin/amdclang++" -O3 -g0 -std=c++17 -D__HIP_HCC_COMPAT_MODE__=1 \
  -cuid="$cuid" -Xoffload-linker --build-id=sha1 -x hip \
  --rocm-path="$rocm" --rocm-device-lib-path="$device_bitcode" \
  --offload-arch=gfx942 --offload-device-only -I"$writer_include" \
  -c Kernels.cpp -o converter.o
"$llvm_bin/clang-offload-bundler" -type=o -unbundle \
  -targets=hipv4-amdgcn-amd-amdhsa--gfx942 -input=converter.o -output=converter.hsaco
```

Use the built `gfx1250_gemm_replay` runner, a functional gfx942 profile, and the same converter for all three GEMMs. Set `original` to the linked original writer GEMM. Repeat with `out` from both device LTO builds.

```sh
for image in "$original" "$out/first.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    --gfx942-narrow-split-row327 "$converter"
done
```
