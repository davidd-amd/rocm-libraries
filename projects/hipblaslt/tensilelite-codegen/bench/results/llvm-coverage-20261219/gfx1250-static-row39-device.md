# Compare gfx1250 Equality row 39 on a GPU

Run this comparison on gfx1250 with ROCm 7.2.4. It launches the pinned TensileLite writer image and the corresponding LLVM image with the same 216-byte packet, 128 threads per workgroup, and compact M64 × N24 × K192 batches. The C and D batch pitch is 1,536 elements and the B batch pitch is 4,608 elements.

Grid 85 exercises the workgroup peer reduction and requires at least 85 active CUs. The test checks every one of its 174,080 allocated FP32 workspace slots, including the 116,736 written peer values and untouched slots. It also checks that all flags reset. Grid 128 assigns a whole batch to each workgroup, passes a null workspace, and checks that its nonnull synchronizer marker stays unchanged. Both routes check all 196,608 D cells, unchanged inputs, and allocation guards.

The benchmark verifies both kernels before timing and checks the result of each timed launch. It alternates which kernel runs first in a pair and publishes samples only after all requested pairs pass. GPU event intervals cover one GEMM launch per arm. Buffer resets and verification run outside those intervals. Each `row39_sample` line reports grid, round, position within the pair, arm and microseconds.

## Prepare the original image

Run from the codegen directory. Set `rocm_repo` to a ROCm Libraries checkout containing the revision below, and set `writer_python` to an interpreter that can import the pinned writer's Python dependencies and compatible rocisa extension. If you already have the reference image, set `ROW39_NATIVE_HSACO` to its path. The script will validate its hash and extract its kernel symbol.

```bash
set -euo pipefail
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm_bin="$rocm/lib/llvm/bin"
out=$(mktemp -d)
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64:$rocm/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
native_image=${ROW39_NATIVE_HSACO:-"$out/native.hsaco"}
if [[ ! -f "$native_image" ]]; then
  git -C "$rocm_repo" worktree add --detach "$out/writer" "$pin"
fi
native_symbol=$(python3 -B bench/prepare-gfx1250-row39-reference.py \
  --rocm-root "$rocm" --writer-root "$out/writer" --writer-python "${writer_python:-python3}" \
  --output "$native_image")
printf '%s  %s\n' d7c25db074169aabc4b4ed34d4c0bd7ccf162c3fa5a240b766b0d215a0e275e0 \
  "$native_image" | sha256sum -c -
```

The preparation script resolves the pinned 96-CU Equality catalog key to solution 39, UID `0uZr0wJGaNrA`. It verifies the original writer source, catalog, assembly and linked image hashes. The assembler step removes the low-half suffix on 193 conversion operands to match ROCm 7.2.4 LLVM 22 syntax. The script verifies the normalized assembly bytes before assembling.

## Build and compare

Set `CXX` to the C++20 host compiler where needed. Use the same ROCm SDK and target for both device LTO builds. The device bitcode linker uses `llvm-config` from the matching LLVM development SDK. Set `LLVM_CONFIG` if it lives outside the ROCm runtime installation.

```bash
cxx=${CXX:-clang++-20}
llvm_config=${LLVM_CONFIG:-"$llvm_bin/llvm-config"}
"$cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" bench/k0-bench.cpp -L"$rocm/lib" -L"$rocm/lib64" \
  -Wl,-rpath,"$rocm/lib" -Wl,-rpath,"$rocm/lib64" -lhipblaslt -lamdhip64 -o "$out/k0-bench"

for lto in OFF ON; do
  build="build-row39-$lto"
  cmake -S . -B "$build" -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE=Release \
    -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
    -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_LLVM_BACKEND_OPT_LEVEL=2 \
    -DTL_ENABLE_LLVM_LTO="$lto" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm_bin/clang++"
  cmake --build "$build" --target generator-llvm-ordinary --parallel
  for grid in 85 128; do
    profile="k0-64x32-wmma32-static-row39-grid${grid}-compact"
    run="$out/$lto-grid$grid"
    mkdir -p "$run"
    "$build/generator-llvm-ordinary" --emit-config "$profile" --target gfx1250 --output "$run/llvm.s"
    "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$run/llvm.s" -o "$run/llvm.o"
    "$llvm_bin/ld.lld" -shared --no-undefined "$run/llvm.o" -o "$run/llvm.hsaco"
    llvm_symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$run/llvm.s")
    pair=("$native_image" "$native_symbol" "$run/llvm.hsaco" "$llvm_symbol")
    "$out/k0-bench" --gfx1250-row39 verify "$grid" "${pair[@]}" >"$run/verification.tsv"
    "$out/k0-bench" --gfx1250-row39 time "$grid" "${pair[@]}" 10 30 >"$run/paired.tsv"
  done
done
printf 'Results in %s\n' "$out"
```

The benchmark builds against real ROCm headers and libraries. CPU checks cover both generated images per grid, the packet passed to HIP, paired sample order, and suppression of all samples following a failure. Physical gfx1250 throughput and runtime remain unmeasured.
