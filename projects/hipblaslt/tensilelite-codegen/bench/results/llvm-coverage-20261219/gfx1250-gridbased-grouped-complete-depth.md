# gfx1250 grouped loads for complete K blocks

On the aligned K1024 fixture, direct vector loads and cooperative B staging
use 16.4–18.1 thousand and 17.7–19.0 thousand wave instructions respectively.
The scalar LLVM kernel uses 106.2–106.5 thousand. The original uses 9.5
thousand and includes tensor DMA into LDS. Both LLVM variants match the
original outputs. The paired GPU timings are still pending.

| Aligned K1024 | Vector memory operations | LDS operations | Fixed LDS |
| --- | ---: | ---: | ---: |
| Original writer | 56 | 1,072 | 64 KiB |
| LLVM scalar | 8,320 | 0 | 0 |
| LLVM direct vector loads | 1,152 | 0 | 0 |
| LLVM cooperative B | 896 | 768 | 2 KiB |

The original also issues 32 tensor-DMA loads. All four images execute
256 WMMA instructions for this fixture. The row uses the existing grouped
launch, traversal, output, and wave32 WMMA builders. The optimization tests
complete output tiles, aligned bases and leading dimensions, and a reduction
length divisible by DepthU at the start of each workgroup. An eligible group
uses the existing aligned load pipeline and full-block K addressing.
Groups outside those conditions use the scalar operand loads.

With both LTO settings, the packed and external variants match the native
144-byte launch ABI, CPU GEMM, argument records and output guards. The cases cover K256 and
K1024, the strided K513 edge, full output tiles with K352/353, independently
odd A and B pitches, and malformed GSU2 with no matrix access. On the
strided edge all three LLVM choices issue 4,240 vector-memory operations
with zero LDS operations. All 316 tested older or scalar assembly outputs
stay byte-identical.
[Counts](gfx1250-gridbased-grouped-complete-depth-instructions.tsv) · [Fallback cases](gfx1250-gridbased-grouped-complete-depth-fallbacks.tsv)

## Measure on gfx1250

Reuse the pinned native image and environment from the
[scalar device recipe](gfx1250-gridbased-grouped-device.md). From the
TensileLite codegen directory, build both staging choices in separate
directories using identical compiler, LLVM and optimization settings.

```bash
set -euo pipefail
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-"$rocm/lib/llvm/bin"}
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
build_root=$(mktemp -d)
for staging in wide-transpose wide-lds-transpose; do
  for lto in OFF ON; do
    build="$build_root/$staging-$lto"
    cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_CXX_COMPILER="$host_cxx" \
      -DTL_LLVM_CONFIG="$llvm_config" -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" \
      -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
      -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto" \
      -DTL_LLVM_GFX1250_K1_STAGING="$staging"
    cmake --build "$build" --target generator-llvm-ordinary
  done
  export GENERATOR_LTO_OFF="$build_root/$staging-OFF/generator-llvm-ordinary"
  export GENERATOR_LTO_ON="$build_root/$staging-ON/generator-llvm-ordinary"
  bash bench/run-gfx1250-gridbased-grouped.sh
  RUN_TIMING=1 bash bench/run-gfx1250-gridbased-grouped.sh
done
```

Each run checks both LTO settings against the same original. The script
records the linked-image checksums and uses paired samples from the original
and the selected LLVM variant. Each workload launches two workgroups.
