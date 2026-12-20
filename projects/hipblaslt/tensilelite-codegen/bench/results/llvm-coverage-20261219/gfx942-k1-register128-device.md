# Compare gfx942 K1 scalar and 128-bit loads on hardware

The HIP runner builds, and all five images passed the same 22 CPU-emulated case/route checks. That covers the pinned original, LLVM scalar and LLVM guarded-wide with device LTO on and off. Each image matched 332,736 D values and preserved 82,066 padding slots. Physical GPU correctness and timing are pending.

## Matched experiment

The baseline is HSS row 0 in `aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at catalog pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its writer is pinned at `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Use that exact linked image, whose SHA-256 is checked below. The 16×16 wave64 MFMA16 kernel uses FP16 A/B, FP32 accumulation and C/D, DepthU32, prefetch 2, A-K/B-N, WGM1/XCC1 and 64 workitems. The v3 full grouped packet uses 144 kernarg bytes, 124-byte packed records and 196-byte external records.

For every fixture and route the three arms use the same allocations and record buffer. Each A/B allocation has the same 32-byte prefix and suffix, including the native writer's scalar/vector boundary slack. Numerical checks include D padding, D allocation guards and exact input-record bytes. The nine directed fixtures exercise aligned K32, mixed batch alignment, each odd stride, each 2-byte shift, K33 with aligned strides and independent M and N edges. The two 80-record groups use 320 workgroups per dispatch. One group has aligned 32×32×64 records. The other rotates odd B stride, shifted A and K65 with aligned strides. These two groups are the timed workloads.

The time command verifies all 66 arm/case/route combinations before it creates HIP timing events or warms up. It then uses all six orders of original, scalar and wide for each case/route, averages the HIP event interval over the launches in each sample, and checks all 66 combinations again. Initialization and comparisons stay outside the timed intervals.

## Build and verify

Run from the repository root. Set `GFX942_ROW0_ORIGINAL` to the pinned writer HSACO. Use host Clang 20.1.2 and the ROCm 7.2.4 AMD LLVM SDK at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Select the gfx942 device explicitly through `HIP_DEVICE` if the host has multiple cards.

```bash
set -euo pipefail
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
runtime=${ROCM_PATH:-/opt/rocm}
register128_receipt="$component/bench/results/llvm-coverage-20261219/gfx942-k1-register128.tsv"
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx942-k1-register128.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
rel=aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml
git -C "$repo" show "$pin:$logic/$rel" > "$out/catalog.yaml"
printf '%s  %s\n' 9b75899870230eb3c3ae741e243d6954e398570ba7d93c3d41deb6ee508061d7 \
  "$out/catalog.yaml" | sha256sum -c
git -C "$repo" rev-parse HEAD > "$out/revision.txt"
uname -a > "$out/host.txt"
"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F f58b06dce1f9c15707c5f808fd002e18c2accf7e "$out/device-clang.txt"
cp "$GFX942_ROW0_ORIGINAL" "$out/original.hsaco"
printf '%s  %s\n' df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602 \
  "$out/original.hsaco" | sha256sum -c

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k1-bench.cpp" "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k1-bench"

symbol() {
  "$llvm/llvm-readobj" --notes "$1" |
    awk '/^    \.name:/ && !found {print $2; found=1}'
}
original_symbol=$(symbol "$out/original.hsaco")
test -n "$original_symbol"
for lto in off on; do
  mkdir -p "$out/$lto"
  cmake -S "$component" -B "$out/build-$lto" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm/llvm-config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="${lto^^}"
  cmake --build "$out/build-$lto" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  gen="$out/build-$lto/generator-llvm-ordinary"
  "$gen" --emit-k1-yaml "$out/catalog.yaml" --output "$out/$lto/scalar.s" \
    --launch-abi standalone-v3 --solution-index 0
  "$gen" --emit-config k1 --target gfx942 --output "$out/$lto/scalar-repeat.s"
  for label in wide wide-repeat; do
    "$gen" --emit-config k1 --target gfx942 --output "$out/$lto/$label.s" --lds-copy register128
  done
  for label in scalar scalar-repeat wide wide-repeat; do
    file="$out/$lto/$label"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$file.s" -o "$file.o"
    "$llvm/ld.lld" -shared --no-undefined "$file.o" -o "$file.hsaco"
  done
  for label in scalar wide; do
    for ext in s o hsaco; do cmp "$out/$lto/$label.$ext" "$out/$lto/$label-repeat.$ext"; done
  done
done
awk 'NR > 1 { print $6 "  " $1 "/" ($2 == "plain" ? "scalar" : "wide") ".hsaco" }' \
  "$register128_receipt" > "$out/generator.sha256"
(cd "$out" && sha256sum -c generator.sha256)
(cd "$out" && sha256sum k1-bench original.hsaco catalog.yaml {off,on}/{scalar,wide}.hsaco > SHA256SUMS)

run_suite() {
  mode=$1
  lto=$2
  shift 2
  scalar="$out/$lto/scalar.hsaco"
  wide="$out/$lto/wide.hsaco"
  "$out/k1-bench" --gfx942-register128 "$mode" "$out/original.hsaco" "$original_symbol" \
    "$scalar" "$(symbol "$scalar")" "$wide" "$(symbol "$wide")" "$@" | tee "$out/$lto-$mode.tsv"
}
for lto in off on; do run_suite verify "$lto"; done
for lto in off on; do run_suite time "$lto" 6 18 20; done
printf 'Receipts: %s\n' "$out"
```

Run the shared-input CPU check with a built rocJitsu runner as needed. For each of the same five images use `TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" IMAGE SYMBOL --gfx942-k1-register128-cases`. It exercises both routes with the same logical inputs, slack and output guards.

Save the revision, toolchain versions, checksum manifest and raw TSVs from both LTO builds. Confirm each timing file contains both verification completion markers. Its sample columns are case, route, round, position, arm and microseconds per launch. Report per-arm medians and interquartile ranges per case/route/LTO, along with the median of the wide/scalar and wide/original ratios measured within the same round. Report aligned and fallback results separately.

## Recreate the pinned writer image

The executable recipe accepts a transferred original HSACO. To rebuild it, use a checkout of the writer revision above and that writer's Python 3.11 environment with PyYAML and its matching rocisa extension. Set `WRITER_TENSILELITE` to the checkout's `projects/hipblaslt/tensilelite` directory and `WRITER_PYTHON` to that environment's Python. Run the following in a fresh scratch directory. `PINNED_CATALOG` points to the hash-checked full HSS YAML from the build recipe, and `LLVM_BIN` points to the pinned SDK.

```bash
export PYTHONPATH="$WRITER_TENSILELITE:$WRITER_TENSILELITE/Tensile/Tests:$WRITER_TENSILELITE/Tensile/Tests/unit/characterization/_codegen:${PYTHONPATH:-}"
export PATH="$ROCM_PATH/bin:$LLVM_BIN:$PATH" PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
"$WRITER_PYTHON" - "$PINNED_CATALOG" <<'PY'
from pathlib import Path
from Tensile.Common import Architectures
import sys
import yaml

Architectures.SUPPORTED_ISA = [(9, 4, 2)]
import codegen_harness

catalog = yaml.load(Path(sys.argv[1]).read_bytes(), Loader=yaml.CSafeLoader)
catalog["Solutions"] = [row for row in catalog["Solutions"] if row["SolutionIndex"] == 0]
assert len(catalog["Solutions"]) == 1
for key in ("ExactLogic", "RangeLogic"):
    if key in catalog:
        catalog[key] = []
Path("single.yaml").write_text(yaml.dump(catalog, Dumper=yaml.CSafeDumper, sort_keys=False))
(name, assembly, error), = codegen_harness.emit_kernels_from_logic("single.yaml", canonical=False, limit=1)
if error:
    raise RuntimeError(f"{name}: {error}")
Path("original.s").write_bytes(assembly.encode())
PY
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj original.s -o original.o
"$LLVM_BIN/ld.lld" -shared --no-undefined original.o -o original.hsaco
printf '%s  %s\n' df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602 original.hsaco | sha256sum -c
export GFX942_ROW0_ORIGINAL="$PWD/original.hsaco"
```
