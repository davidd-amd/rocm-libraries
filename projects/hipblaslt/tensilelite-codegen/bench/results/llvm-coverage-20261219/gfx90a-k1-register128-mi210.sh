#!/usr/bin/env bash
set -euo pipefail

recipe=$(cd "$(dirname "$0")" && pwd)
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
runtime=${ROCM_PATH:-/opt/rocm}
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
host_cxx=${CXX:-/usr/bin/clang++-20}
compare_b=${COMPARE_B_STAGING:-0}
prefetch=${PREFETCH_GLOBAL_READ:-2}
mode_flag=--gfx90a-register128
default_rounds=18
default_receipt=gfx90a-k1-register128.tsv
labels=(scalar wide)
case $compare_b in
  0) ;;
  1)
    mode_flag=--gfx90a-register128-five
    default_rounds=20
    default_receipt=gfx90a-k1-b-wide.tsv
    labels+=(b ab)
    ;;
  *) echo "COMPARE_B_STAGING must be 0 or 1" >&2; exit 2 ;;
esac
prefetch_args=()
case $prefetch in
  0|1)
    if [[ $compare_b != 1 ]]; then
      echo "PREFETCH_GLOBAL_READ=$prefetch requires COMPARE_B_STAGING=1" >&2
      exit 2
    fi
    prefetch_args=(--prefetch "$prefetch")
    default_receipt="gfx90a-k1-pgr${prefetch}.tsv"
    ;;
  2) ;;
  *) echo "PREFETCH_GLOBAL_READ must be 0, 1, or 2" >&2; exit 2 ;;
esac
receipt=${REGISTER128_REFERENCE_TSV:-"$recipe/$default_receipt"}
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
out=$(mktemp -d "${TMPDIR:-/tmp}/gfx90a-k1-pgr${prefetch}.XXXXXX")
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
printf 'prefetch_global_read\tstaging_comparison\tnative_solution_index\treference_manifest\n%s\t%s\t2\t%s\n' \
  "$prefetch" "$mode_flag" "${receipt##*/}" > "$out/cohort.tsv"
echo "Writing prefetch $prefetch receipts to $out"

catalog_pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
rel=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml
git -C "$repo" show "$catalog_pin:$logic/$rel" > "$out/catalog.yaml"
printf '%s  %s\n' 8bbceb0cc1f80d9186b8029023e51645d410de1f08fad2ad87d5bb100c5aec30 \
  "$out/catalog.yaml" | sha256sum -c
git -C "$repo" rev-parse HEAD > "$out/revision.txt"
(cd "$component" && sha256sum bench/{k1-bench.cpp,k1-catalog-inputs.hpp,gfx1250-gemm-rocjitsu.cpp,k1-bench-input-test.cpp}) \
  > "$out/benchmark-sources.sha256"
uname -a > "$out/host.txt"
"$host_cxx" --version | tee "$out/host-cxx.txt"
grep -F "clang version 20.1.2" "$out/host-cxx.txt"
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
read -r -a host_flags <<< "${CXXFLAGS:-}"
read -r -a link_flags <<< "${LDFLAGS:-}"
"$host_cxx" "${host_flags[@]}" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k1-bench.cpp" "${link[@]}" "${link_flags[@]}" \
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
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="${lto^^}"
  cmake --build "$out/build-$lto" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  gen="$out/build-$lto/generator-llvm-ordinary"
  emit=("$gen" --emit-config k1-32x32-mfma16 --target gfx90a --output)
  if [[ $prefetch == 2 ]]; then
    "$gen" --emit-k1-yaml "$out/catalog.yaml" --output "$out/$lto/scalar.s" \
      --launch-abi standalone-v3 --solution-index 2
  else
    "${emit[@]}" "$out/$lto/scalar.s" "${prefetch_args[@]}" --operand-layout b-k
  fi
  "${emit[@]}" "$out/$lto/scalar-repeat.s" "${prefetch_args[@]}" --operand-layout b-k
  for label in "${labels[@]:1}"; do
    copy=register128
    [[ $label == wide ]] || copy+="-$label"
    "${emit[@]}" "$out/$lto/$label.s" "${prefetch_args[@]}" --operand-layout b-k --lds-copy "$copy"
    "${emit[@]}" "$out/$lto/$label-repeat.s" "${prefetch_args[@]}" --operand-layout b-k --lds-copy "$copy"
  done
  for label in "${labels[@]}"; do
    for repeat in '' -repeat; do
      file="$out/$lto/$label$repeat"
      "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$file.s" -o "$file.o"
      "$llvm/ld.lld" -shared --no-undefined "$file.o" -o "$file.hsaco"
    done
    for ext in s o hsaco; do cmp "$out/$lto/$label.$ext" "$out/$lto/$label-repeat.$ext"; done
  done
done
if [[ $prefetch != 2 ]]; then
  awk -F '\t' -v depth="$prefetch" 'NR == 1 {
    if ($1 != "lto" || $2 != "prefetch" || $3 != "arm" || $6 != "hsaco_sha256") exit 1
    next
  }
  $2 == depth {
    lto = tolower($1)
    if (lto !~ /^(off|on)$/ || $3 !~ /^(scalar|a|b|ab)$/ || seen[lto,$3]++) exit 1
    arm = ($3 == "a" ? "wide" : $3)
    printf "%s  %s/%s.s\n%s  %s/%s.o\n%s  %s/%s.hsaco\n", $4, lto, arm, $5, lto, arm, $6, lto, arm
    ++verified
  }
  END { if (verified != 8) exit 1 }' "$receipt" > "$out/generator.sha256"
elif [[ $compare_b == 1 ]]; then
  awk -F '\t' 'NR == 1 {
    if ($1 != "device_lto" || $2 != "arm" || $5 != "image_sha256") exit 1
    next
  }
  {
    if ($1 !~ /^(off|on)$/ || $2 !~ /^(scalar|a|b|ab)$/ || seen[$1,$2]++) exit 1
    arm = ($2 == "a" ? "wide" : $2)
    printf "%s  %s/%s.s\n%s  %s/%s.o\n%s  %s/%s.hsaco\n", $3, $1, arm, $4, $1, arm, $5, $1, arm
  }
  END { if (NR != 9) exit 1 }' "$receipt" > "$out/generator.sha256"
else
  awk 'NR > 1 {
    printf "%s  %s/%s.hsaco\n", $6, $1, ($2 == "plain" ? "scalar" : "wide")
  }' "$receipt" > "$out/generator.sha256"
fi
(cd "$out" && sha256sum -c generator.sha256)
{
  cd "$out"
  sha256sum k1-bench original.hsaco catalog.yaml
  for lto in off on; do
    for label in "${labels[@]}"; do sha256sum "$lto/$label.hsaco"; done
  done
} > "$out/SHA256SUMS"
if [[ ${PREPARE_ONLY:-0} != 1 ]]; then
  export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  run_suite() {
    local mode=$1 lto=$2 label image kernel expected_marker log
    shift 2
    local -a images=("$out/original.hsaco" "$original_symbol")
    for label in "${labels[@]}"; do
      image="$out/$lto/$label.hsaco"
      kernel=$(symbol "$image")
      test -n "$kernel"
      images+=("$image" "$kernel")
    done
    expected_marker=verification_complete
    [[ $mode == verify ]] || expected_marker=postverification_complete
    log="$out/$lto-$mode.tsv"
    {
      if [[ $compare_b == 1 ]]; then
        printf 'cohort\tgfx90a-row-2\tprefetch_global_read\t%s\tdevice_lto\t%s\n' "$prefetch" "$lto"
      fi
      "$out/k1-bench" "$mode_flag" "$mode" "${images[@]}" "$@"
    } | tee "$log.incomplete"
    grep -Fqx "$expected_marker" "$log.incomplete"
    mv "$log.incomplete" "$log"
  }
  for lto in off on; do run_suite verify "$lto"; done
  if [[ ${VERIFY_ONLY:-0} != 1 ]]; then
    for lto in off on; do
      run_suite time "$lto" "${WARMUPS:-6}" "${ROUNDS:-$default_rounds}" "${LAUNCHES_PER_SAMPLE:-20}"
    done
  fi
fi
printf 'Receipts: %s\n' "$out"
