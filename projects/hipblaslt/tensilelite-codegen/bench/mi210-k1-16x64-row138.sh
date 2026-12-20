#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

: "${ORIGINAL_HSACO:?Set ORIGINAL_HSACO to the pinned row-138 native code object}"
if [[ -z ${COMPONENT:-} ]]; then
  repo=$(git rev-parse --show-toplevel)
  COMPONENT="$repo/projects/hipblaslt/tensilelite-codegen"
fi
component=$(realpath "$COMPONENT")
original=$(realpath "$ORIGINAL_HSACO")
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
hipblaslt=${HIPBLASLT_ROOT:-"$runtime"}
llvm="${LLVM_BIN:-$sdk/lib/llvm/bin}"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/mi210-k1-row138.XXXXXX")
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
row=138
uid=0uTnqGnKS5H3
configuration=k1-16x64-mfma16-hhs-compact-k-k-depth64
abi=standalone-v3-104
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
source_path=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HHS_BH_GG.yaml
catalog="$out/catalog.yaml"
if [[ -n ${PINNED_CATALOG:-} ]]; then
  cp "$PINNED_CATALOG" "$catalog"
else
  repo=${repo:-$(git -C "$component" rev-parse --show-toplevel)}
  git -C "$repo" show "$pin:$logic/$source_path" >"$catalog"
fi

printf 'output\t%s\n' "$out"
printf 'source\t%s\t%s\t%s\t%s\n' "$pin" "$source_path" "$row" "$uid" >"$out/source.tsv"
sha256sum "$component"/{main.cpp,generation.cpp,app/k0-yaml.cpp,app/k1-configuration.hpp,bench/k1-bench.cpp,bench/k1-catalog-inputs.hpp} \
  >"$out/component-files.sha256"
printf 'b49221e0a3533d871d3a3ab9b564681b960ca6ebf3083c63c64a0dc72d233666  %s\n' "$catalog" >"$out/inputs.sha256"
printf 'c80d3c3f2b516ddd50b565189ebd27323c3fc32688b2944598f079403df23f08  %s\n' "$original" >>"$out/inputs.sha256"
sha256sum --check "$out/inputs.sha256"
"$host_cxx" --version | tee "$out/host-clang.txt"
grep -Eq 'clang version 20\.1\.2' "$out/host-clang.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
"${llvm_config}" --version >"$out/llvm-config.txt"

if [[ -n ${K1_BENCH:-} ]]; then
  bench=$(realpath "$K1_BENCH")
else
  libs=()
  for library in amdhip64 hipblaslt; do
    prefix="$runtime"
    [[ $library != hipblaslt ]] || prefix="$hipblaslt"
    libdir="$prefix/lib"
    [[ -f "$libdir/lib$library.so" ]] || libdir="$prefix/lib64"
    test -f "$libdir/lib$library.so"
    libs+=("-L$libdir" "-Wl,-rpath,$libdir")
  done
  bench="$out/k1-bench"
  "$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
    -isystem "$runtime/include" -isystem "$hipblaslt/include" "$component/bench/k1-bench.cpp" \
    "${libs[@]}" -lhipblaslt -lamdhip64 -o "$bench"
fi
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64:$hipblaslt/lib:$hipblaslt/lib64:$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}

assemble() {
  local stem=$1
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$stem.s" -o "$stem.o"
  "$llvm/ld.lld" -shared --no-undefined "$stem.o" -o "$stem.hsaco"
}
kernel_symbol() {
  awk '/^    \.name:/ && !seen++ { print $2 }' "$1"
}
"$llvm/llvm-readobj" --notes "$original" >"$out/original.notes"
native_symbol=$(kernel_symbol "$out/original.notes")
test -n "$native_symbol"

for lto in OFF ON; do
  folder="$out/$lto"
  mkdir "$folder"
  variable="GENERATOR_$lto"
  generator=${!variable:-}
  if [[ -z $generator ]]; then
    build="$out/build-$lto"
    cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
      -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
      -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
      -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_LLVM_K1_64BIT_TILE_ROUNDING=OFF -DTL_ENABLE_LLVM_LTO="$lto"
    cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
    generator="$build/generator-llvm-ordinary"
  fi
  test -x "$generator"
  "$generator" --inspect-k1-yaml "$catalog" >"$folder/inspection.json"
  python3 - "$folder/inspection.json" "$row" "$configuration" "$abi" <<'PY'
import json
import sys
from pathlib import Path

report, row, config, abi = sys.argv[1:]
selected, = [r for r in json.loads(Path(report).read_text())["solutions"] if r["solution_index"] == int(row)]
if (selected["status"], selected["configuration"], selected["launch_abi"]) != ("accepted", config, abi):
    raise SystemExit(f"Incorrect catalog selection {selected}")
PY
  for run in first repeat; do
    "$generator" --emit-k1-yaml "$catalog" --output "$folder/$run.s" --launch-abi "$abi" --solution-index "$row"
    assemble "$folder/$run"
  done
  "$generator" --emit-config "$configuration" --target gfx90a --output "$folder/named.s"
  cmp "$folder/first.s" "$folder/named.s"
  for suffix in s o hsaco; do cmp "$folder/first.$suffix" "$folder/repeat.$suffix"; done

  case "$lto" in
    OFF)
      hashes=(542f610b95fd665f39b0c7d534253d32405236e15f1d37f3bc4089f560bc3faf
              d72b0b0e89c6991df98c94e9030f6027bb1972d1887f9976f480650370c173a4
              08481da27df63f911c968f12b13305662e4832614e97204f9546da484c659108)
      ;;
    ON)
      hashes=(df26bd7f644cb2f58d4c300fbfe95fc20c6b7a49e1b0a0c12b600038abfb9646
              2acb92738fe3771435c632743580238fce49a0154139a76d8fb7d57a3286073a
              485a0a4de5f3e833a96017408c2f29a6d2633205e9892a15aa1d8899adda69eb)
      ;;
  esac
  printf '%s  %s\n' "${hashes[0]}" "$folder/first.s" "${hashes[1]}" "$folder/first.o" \
    "${hashes[2]}" "$folder/first.hsaco" >"$folder/expected.sha256"
  sha256sum --check "$folder/expected.sha256"
  "$llvm/llvm-readobj" --notes "$folder/first.hsaco" >"$folder/first.notes"
  PYTHONPATH="$component${PYTHONPATH:+:$PYTHONPATH}" PYTHONDONTWRITEBYTECODE=1 \
  python3 - "$out/original.notes" "$folder/first.notes" <<'PY'
from pathlib import Path
import sys

from test_k0_composition import metadata_contract

native, generated = (metadata_contract(Path(name).read_text()) for name in sys.argv[1:])
fields = ("kernarg_segment_size", "kernarg_segment_align", "max_flat_workgroup_size", "wavefront_size")

def layout(note):
    return note["version"], note["args"], tuple(note["kernel"][name] for name in fields)

if layout(native) != layout(generated) or len(generated["args"]) != 22 or (
        generated["kernel"]["kernarg_segment_size"], generated["kernel"]["max_flat_workgroup_size"]) != ("104", "256"):
    raise SystemExit("Native and LLVM compact launch metadata differ")
PY
done

if [[ ${PREPARE_ONLY:-0} == 1 ]]; then
  printf 'preparation_complete\t%s\n' "$out"
  exit 0
fi

for lto in OFF ON; do
  folder="$out/$lto"
  llvm_symbol=$(kernel_symbol "$folder/first.notes")
  test -n "$llvm_symbol"
  "$bench" --gfx90a-16x64-hhs-compact verify "$original" "$native_symbol" "$folder/first.hsaco" "$llvm_symbol" \
    | tee "$folder/verify.tsv"
  for arm in original llvm; do
    for route in packed external; do
      grep -Fx "$(printf 'compact_verified\t%s\t%s\t3\t36\t23502' "$arm" "$route")" "$folder/verify.tsv" >/dev/null
    done
  done
done
printf 'verification_complete\t%s\n' "$out"
