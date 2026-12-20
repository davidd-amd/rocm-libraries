#!/usr/bin/env bash
set -euo pipefail

recipe=$(cd "$(dirname "$0")" && pwd)
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
runtime=${ROCM_PATH:-/opt/rocm}
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
host_cxx=${CXX:-/usr/bin/clang++-20}
receipt=${REGISTER128_REFERENCE_TSV:-"$recipe/gfx90a-k1-register128.tsv"}
out=$(mktemp -d "${TMPDIR:-/tmp}/gfx90a-k1-register128.XXXXXX")
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
echo "Writing receipts to $out"

catalog_pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
rel=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml
git -C "$repo" show "$catalog_pin:$logic/$rel" > "$out/catalog.yaml"
printf '%s  %s\n' 8bbceb0cc1f80d9186b8029023e51645d410de1f08fad2ad87d5bb100c5aec30 \
  "$out/catalog.yaml" | sha256sum -c
git -C "$repo" rev-parse HEAD > "$out/revision.txt"
uname -a > "$out/host.txt"
"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F f58b06dce1f9c15707c5f808fd002e18c2accf7e "$out/device-clang.txt"

if [[ -n ${GFX90A_ROW2_ORIGINAL:-} ]]; then
  cp "$GFX90A_ROW2_ORIGINAL" "$out/original.hsaco"
else
  bash "$recipe/gfx90a-k1-register128-writer.sh" "$out/writer"
  cp "$out/writer/original.hsaco" "$out/original.hsaco"
fi
printf '%s  %s\n' 72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366 \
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
    --launch-abi standalone-v3 --solution-index 2
  emit=("$gen" --emit-config k1-32x32-mfma16 --target gfx90a --output)
  "$gen" --emit-config k1-32x32-mfma16 --target gfx90a --output "$out/$lto/scalar-repeat.s" --operand-layout b-k
  for label in wide wide-repeat; do
    "${emit[@]}" "$out/$lto/$label.s" --operand-layout b-k --lds-copy register128
  done
  for label in scalar scalar-repeat wide wide-repeat; do
    file="$out/$lto/$label"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$file.s" -o "$file.o"
    "$llvm/ld.lld" -shared --no-undefined "$file.o" -o "$file.hsaco"
  done
  for label in scalar wide; do
    for ext in s o hsaco; do cmp "$out/$lto/$label.$ext" "$out/$lto/$label-repeat.$ext"; done
  done
done
awk 'NR > 1 {
  printf "%s  %s/%s.hsaco\n", $6, $1, ($2 == "plain" ? "scalar" : "wide")
}' "$receipt" > "$out/generator.sha256"
(cd "$out" && sha256sum -c generator.sha256)
(cd "$out" && sha256sum k1-bench original.hsaco catalog.yaml {off,on}/{scalar,wide}.hsaco > SHA256SUMS)

run_suite() {
  local mode=$1 lto=$2 scalar wide scalar_symbol wide_symbol
  shift 2
  scalar="$out/$lto/scalar.hsaco"
  wide="$out/$lto/wide.hsaco"
  scalar_symbol=$(symbol "$scalar")
  wide_symbol=$(symbol "$wide")
  test -n "$scalar_symbol"
  test -n "$wide_symbol"
  "$out/k1-bench" --gfx90a-register128 "$mode" "$out/original.hsaco" "$original_symbol" \
    "$scalar" "$scalar_symbol" "$wide" "$wide_symbol" "$@" | tee "$out/$lto-$mode.tsv"
}
for lto in off on; do run_suite verify "$lto"; done
if [[ ${VERIFY_ONLY:-0} != 1 ]]; then
  for lto in off on; do
    run_suite time "$lto" "${WARMUPS:-6}" "${ROUNDS:-18}" "${LAUNCHES_PER_SAMPLE:-20}"
  done
fi
printf 'Receipts: %s\n' "$out"
