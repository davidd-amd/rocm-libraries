#!/usr/bin/env bash
set -euo pipefail

recipe=$(cd "$(dirname "$0")" && pwd)
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
runtime=${ROCM_PATH:-/opt/rocm}
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
prefetch=${PREFETCH_GLOBAL_READ:-2}
compare_a=${COMPARE_A_STAGING:-0}
prefetch_args=()
depth_suffix=
manifest_offset=0
case $prefetch in
  0|1)
    prefetch_args=(--prefetch "$prefetch")
    manifest=gfx942-k1-prefetch.tsv
    manifest_offset=1
    depth_suffix="-pgr$prefetch"
    ;;
  2) manifest=gfx942-k1-b-only.tsv ;;
  *) echo "PREFETCH_GLOBAL_READ must be 0, 1, or 2" >&2; exit 2 ;;
esac
case $compare_a in
  0)
    comparison=four
    arms=(scalar b ab)
    default_rounds=12
    ;;
  1)
    comparison=five
    arms=(scalar a b ab)
    default_rounds=20
    manifest=gfx942-k1-a-only.tsv
    manifest_offset=1
    ;;
  *) echo "COMPARE_A_STAGING must be 0 or 1" >&2; exit 2 ;;
esac
mode_flag="--gfx942-register128-$comparison"
output_prefix="gfx942-k1-row0-$comparison$depth_suffix"
original=${GFX942_ROW0_ORIGINAL:?set GFX942_ROW0_ORIGINAL to the pinned native code object}
out=$(mktemp -d "${TMPDIR:-/tmp}/$output_prefix.XXXXXX")
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
printf 'prefetch_global_read\tstaging_comparison\tnative_solution_index\treference_manifest\n%s\t%s\t0\t%s\n' \
  "$prefetch" "$mode_flag" "$manifest" > "$out/cohort.tsv"
echo "Writing receipts to $out"

pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
rel=aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml
git -C "$repo" show "$pin:$logic/$rel" > "$out/catalog.yaml"
printf '%s  %s\n' 9b75899870230eb3c3ae741e243d6954e398570ba7d93c3d41deb6ee508061d7 \
  "$out/catalog.yaml" | sha256sum -c
cp "$original" "$out/original.hsaco"
printf '%s  %s\n' df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602 \
  "$out/original.hsaco" | sha256sum -c
git -C "$repo" rev-parse HEAD > "$out/revision.txt"
(cd "$component" && sha256sum bench/{k1-bench.cpp,k1-catalog-inputs.hpp,gfx1250-gemm-rocjitsu.cpp,k1-bench-input-test.cpp}) \
  > "$out/benchmark-sources.sha256"
uname -a > "$out/host.txt"
"$host_cxx" --version | tee "$out/host-cxx.txt"
grep -F 'clang version 20.1.2' "$out/host-cxx.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F f58b06dce1f9c15707c5f808fd002e18c2accf7e "$out/device-clang.txt"

awk -F '\t' -v depth="$prefetch" -v offset="$manifest_offset" \
  -v compare_a="$compare_a" -v expected="$((2*${#arms[@]}))" 'NR == 1 {
  if ($1 != "lto" || (offset && $2 != "prefetch") || $(2+offset) != "arm" ||
      $(3+offset) != "assembly_sha256" || $(4+offset) != "object_sha256" ||
      $(5+offset) != "hsaco_sha256") exit 1
  next
}
offset && $2 != depth { next }
{
  lto = tolower($1)
  arm = $(2+offset)
  if (lto !~ /^(off|on)$/ || !(arm ~ /^(scalar|b|ab)$/ || (compare_a && arm == "a")) || seen[lto,arm]++) exit 1
  printf "%s  %s/%s.s\n%s  %s/%s.o\n%s  %s/%s.hsaco\n", $(3+offset), lto, arm, \
    $(4+offset), lto, arm, $(5+offset), lto, arm
  ++checked
}
END { if (checked != expected) exit 1 }' "$recipe/$manifest" > "$out/generator.sha256"

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
read -r -a host_flags <<< "${CXXFLAGS:-}"
read -r -a link_flags <<< "${LDFLAGS:-}"
"$host_cxx" "${host_flags[@]}" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k1-bench.cpp" "${link[@]}" "${link_flags[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k1-bench"

symbols() {
  "$llvm/llvm-readobj" --notes "$1" | awk '/^    \.name:/ && !found {print $2; found=1}'
}
for lto in off on; do
  mkdir -p "$out/$lto"
  cmake -S "$component" -B "$out/build-$lto" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="${lto^^}"
  cmake --build "$out/build-$lto" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  generator="$out/build-$lto/generator-llvm-ordinary"
  emit=("$generator" --emit-config k1 --target gfx942 --output)
  if [[ $prefetch == 2 ]]; then
    "$generator" --emit-k1-yaml "$out/catalog.yaml" --output "$out/$lto/scalar.s" \
      --launch-abi standalone-v3 --solution-index 0
  else
    "${emit[@]}" "$out/$lto/scalar.s" "${prefetch_args[@]}"
  fi
  "${emit[@]}" "$out/$lto/scalar-repeat.s" "${prefetch_args[@]}"
  for repeat in '' -repeat; do
    if [[ $compare_a == 1 ]]; then
      "${emit[@]}" "$out/$lto/a$repeat.s" "${prefetch_args[@]}" --lds-copy register128-a
    fi
    "${emit[@]}" "$out/$lto/b$repeat.s" "${prefetch_args[@]}" --lds-copy register128-b
    "${emit[@]}" "$out/$lto/ab$repeat.s" "${prefetch_args[@]}" --lds-copy register128
    for arm in "${arms[@]}"; do
      path="$out/$lto/$arm$repeat"
      "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$path.s" -o "$path.o"
      "$llvm/ld.lld" -shared --no-undefined "$path.o" -o "$path.hsaco"
    done
  done
  for arm in "${arms[@]}"; do
    for ext in s o hsaco; do cmp "$out/$lto/$arm.$ext" "$out/$lto/$arm-repeat.$ext"; done
  done
done
(cd "$out" && sha256sum -c generator.sha256)
hash_files=(k1-bench original.hsaco catalog.yaml)
for lto in off on; do
  for arm in "${arms[@]}"; do hash_files+=("$lto/$arm.hsaco"); done
done
(cd "$out" && sha256sum "${hash_files[@]}" > SHA256SUMS)

run_suite() {
  local mode=$1 lto=$2 arm path kernel marker log
  shift 2
  local -a images=() code_objects=("$out/original.hsaco")
  for arm in "${arms[@]}"; do code_objects+=("$out/$lto/$arm.hsaco"); done
  for path in "${code_objects[@]}"; do
    kernel=$(symbols "$path")
    test -n "$kernel"
    images+=("$path" "$kernel")
  done
  marker=verification_complete
  [[ $mode == verify ]] || marker=postverification_complete
  log="$out/$lto-$mode.tsv"
  {
    printf 'cohort\tgfx942-row-0\tprefetch_global_read\t%s\tdevice_lto\t%s' "$prefetch" "$lto"
    if [[ $compare_a == 1 ]]; then printf '\tstaging_comparison\t%s' "$mode_flag"; fi
    printf '\n'
    "$out/k1-bench" "$mode_flag" "$mode" "${images[@]}" "$@"
  } | tee "$log.incomplete"
  grep -Fqx "$marker" "$log.incomplete"
  mv "$log.incomplete" "$log"
}

if [[ ${PREPARE_ONLY:-0} != 1 ]]; then
  export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  for lto in off on; do run_suite verify "$lto"; done
  if [[ ${VERIFY_ONLY:-0} != 1 ]]; then
    for lto in off on; do
      run_suite time "$lto" "${WARMUPS:-6}" "${ROUNDS:-$default_rounds}" "${LAUNCHES_PER_SAMPLE:-20}"
    done
  fi
fi
printf 'Receipts: %s\n' "$out"
