# Verify gfx950 HHS 32×64 packed workspace

Two explicit LLVM profiles reproduce the pinned writer's four-part FP32 workspace arrangement and FP16 D. Each case passed CPU replay with device LTO on and off at K512 and K2049. The device commands below compare the same inputs on physical gfx950 and emit verification results only. [Pinned native and generated hashes](gfx950-stream-k-hhs-packed-n64-replay.tsv)

| Input layout | Pinned Origami solution | LLVM profile | Device comparison |
|---|---|---|---|
| M-contiguous A, N-contiguous B | 153 `0uR2gHkFul3k` | `k0-32x64-sk5-split4-depth128-hhs-mn-packed-workspace` | `153-32x64-hhs-mn-packed` |
| M-contiguous A, K-contiguous B | 180 `0uR2gHnOB7XO` | `k0-32x64-sk5-split4-depth128-hhs-mk-packed-workspace` | `180-32x64-hhs-mk-packed` |

Both use FP16 A/B/C/D, FP32 accumulation, four split parts, the 216-byte v3 launch packet and all 41 ordered argument records. Each workspace vector contains four adjacent M values. The M/N profile uses a 2×2 wave group with 1×2 fragments per wave. M/K uses 1×4 with 2×1 fragments. The shared mapping uses those two dimensions to address publish and ordered readback through the same functions.

The original code objects come from writer commit `507324fffa540b53e9e2d4da45ddce57742c5417`. They use PGR3 with direct-to-LDS A/B and reserve 101,376 bytes of LDS. The LLVM profiles use the existing two-block prefetch, a 32-element LDS panel and scalar workspace memory instructions. Each reserves 6,788 bytes of LDS. CPU replay verifies the float values at the native physical workspace positions. It leaves the native instruction schedule and hardware timing as separate questions.

The current LLVM queue accepts the all-split route with at least two output tiles and a grid from `min(8, work_items)` through `work_items`. The writer also accepts the bounded single-tile packet with four items and grid eight. Use the two-tile fixtures below. The YAML selectors stay closed for these rows.

## Build and verify

Use Clang 20 and ROCm 7.2.4. Set `WRITER_ROOT` to a checkout of the pinned writer commit and `WRITER_PYTHON` to the Python environment with that checkout's writer dependencies and built rocisa. The prepare helper verifies the full catalog, writer source, assembly, object, HSACO and exact symbol. A prebuilt original at the output path also passes through its hash checks. [Writer environment](gfx950-stream-k-bbs-mixed-benchmark.md)

```bash
set -euo pipefail
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx950-hhs-packed.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm/llvm-config" --version | tee "$out/llvm-config.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
git -C "$repo" rev-parse HEAD > "$out/revision.txt"

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k0-bench.cpp" "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"

for layout in mn mk; do
  python3 "$component/bench/prepare-gfx950-stream-k-row162.py" \
    --hhs-packed-layout "$layout" --writer-root "${WRITER_ROOT:?}" \
    --writer-python "${WRITER_PYTHON:?}" --rocm-root "$sdk" \
    --output "$out/native-$layout.hsaco" | tee "$out/native-$layout.txt"
done

for lto in OFF ON; do
  build="$out/build-$lto"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm/llvm-config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for layout in mn mk; do
    row=153-32x64-hhs-mn-packed
    [[ $layout == mn ]] || row=180-32x64-hhs-mk-packed
    base="$out/llvm-$layout-$lto"
    config="k0-32x64-sk5-split4-depth128-hhs-$layout-packed-workspace"
    "$build/generator-llvm-ordinary" --emit-config "$config" --target gfx950 --output "$base.s"
    "$build/generator-llvm-ordinary" --emit-config "$config" --target gfx950 --output "$base-repeat.s"
    cmp "$base.s" "$base-repeat.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared "$base.o" -o "$base.hsaco"
    llvm_symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$base.s")
    native_symbol=$(tail -n 1 "$out/native-$layout.txt")
    "$out/k0-bench" --stream-k-catalog verify "$row" "$out/native-$layout.hsaco" "$native_symbol" \
      "$base.hsaco" "$llvm_symbol" | tee "$base-verify.tsv"
  done
done
```

The device runner checks both LDS allocations, then checks 4,096 D values, 16,384 FP32 workspace slots and guards for both images at each K. It keeps timing disabled for both profiles. Physical GPU correctness remains to be measured.

For CPU integration, configure the existing `llvm-k0-gfx950-stream-k` and optional `llvm-k0-gfx950-stream-k-rocjitsu` CTests. The latter uses the shared profile fixture through `--gfx950-stream-k-device-catalog`.
