#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

mode=${1:-verify}
cohort=${2:-paired}
if [[ $# -gt 2 || ($mode != verify && $mode != time) || ($cohort != paired && $cohort != offsets && $cohort != row245 && $cohort != row399 && $cohort != row399-hss && $cohort != row93-bbs) ]]; then
  printf 'Usage: %s [verify|time] [paired|offsets|row245|row399|row399-hss|row93-bbs]\n' "$0" >&2
  exit 2
fi
arms=(default paired-read128)
verify_mode=--gfx942-row281-paired-read128
timed_arms=(default paired-read128)
rounds=18
row=281
uid=0uR2vqwI49FG
tile=16x128
depth=64
precision=hhs
manifest_suffix=
catalog_sha=d9a3406a6d48b7424b5cb53d5ee8ef75e9e9d613a48b743651720acd3e1a086c
native_sha=72a9408836a930b20194bd94e4a68cb3ae75a0e9c4ec9a2a0ba5da2fe8019861
if [[ $cohort == offsets ]]; then
  arms+=(offset32 offset32-unroll)
  verify_mode=--gfx942-row281-paired-offsets
  timed_arms=(paired-read128 offset32 offset32-unroll)
  rounds=24
fi
if [[ $cohort == row245 ]]; then
  row=245
  uid=0uR2vqwLf9dZ
  tile=64x48
  native_sha=b2cf727d4e718122f31e4aaeae8ff912a36d3eec399ff94c84dd4b775c24e5c0
  verify_mode=--gfx942-row245-paired-read128
  arms=(paired-read128 offset32)
  timed_arms=("${arms[@]}")
  native_request=${ORIGINAL_ROW245:?Set ORIGINAL_ROW245 to the pinned native gfx942 HHS row-245 code object}
elif [[ $cohort == row399 || $cohort == row399-hss ]]; then
  row=399
  uid=0uR2vqw9Ts68
  tile=64x48
  depth=128
  native_sha=536e139237e813e74295148a26807c99cfbe87bcd2d1de47b81842c198b3f91e
  verify_mode=--gfx942-row399-paired-read128
  arms=(paired-read128)
  timed_arms=("${arms[@]}")
  rounds=20
  if [[ $cohort == row399-hss ]]; then
    precision=hss
    manifest_suffix=-hss
    catalog_sha=f433726a97f9247963b2eb169c9eff2f59b2f70deff9f4623e41f9c50e17aff9
    uid=0uR2vqy1W9La
    native_sha=99a3317b3fb96eeeceecb0810275e15e3bea6aee39b8f77bf3e358b5a3068a9e
    verify_mode=--gfx942-row399-hss-paired-read128
    native_request=${ORIGINAL_ROW399_HSS:?Set ORIGINAL_ROW399_HSS to the pinned native gfx942 HSS row-399 code object}
  else
    native_request=${ORIGINAL_ROW399:?Set ORIGINAL_ROW399 to the pinned native gfx942 HHS row-399 code object}
  fi
elif [[ $cohort == row93-bbs ]]; then
  row=93
  precision=bbs
  uid=0uR2vqiVXVLw
  tile=64x48
  depth=128
  catalog_sha=166d784c1bab8de58e64f1effb8930285be6efb8d34d20ca8bfe26495312f4fc
  native_sha=a0ecc2188f5113a7d1a0983b6a698b37f1232ee46d0709866ecb5185481ebad3
  verify_mode=--gfx942-row93-bbs-paired-read128
  arms=(paired-read128)
  timed_arms=("${arms[@]}")
  rounds=20
  native_request=${ORIGINAL_ROW93_BBS:?Set ORIGINAL_ROW93_BBS to the pinned native gfx942 BBS row-93 code object}
else
  native_request=${ORIGINAL_ROW281:?Set ORIGINAL_ROW281 to the pinned native gfx942 HHS row-281 code object}
fi
component=$(realpath "${COMPONENT:-$(dirname "$0")/..}")
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
hipblaslt=${HIPBLASLT_ROOT:-"$runtime"}
llvm=${LLVM_BIN:-"$sdk/lib/llvm/bin"}
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
cxx=${CXX:-/usr/bin/clang++-20}
stage=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/gfx942-row${row}-paired.XXXXXX")
trap 'rm -f -- "$stage/OFF/pending-time.tsv" "$stage/ON/pending-time.tsv"' EXIT
native=$(realpath "$native_request")
manifest="$component/bench/gfx942-row${row}-paired${manifest_suffix}.tsv"
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
catalog_path=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_${precision^^}_BH_Bias_GG_HAS_SAV_UserArgs.yaml
catalog="$stage/catalog.yaml"
if [[ -n ${PINNED_CATALOG:-} ]]; then
  cp "$PINNED_CATALOG" "$catalog"
else
  git -C "$component" show "$pin:$catalog_path" >"$catalog"
fi
printf 'output\t%s\n' "$stage"
printf '%s  %s\n' "$catalog_sha" "$catalog" \
  "$native_sha" "$native" >"$stage/inputs.sha256"
sha256sum --check "$stage/inputs.sha256"
printf '%s\t%s\t%s\t%s\n' "$pin" "$catalog_path" "$row" "$uid" >"$stage/source.tsv"
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64:$hipblaslt/lib:$hipblaslt/lib64:$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
"$cxx" --version >"$stage/host-clang.txt"
"$llvm/clang++" --version >"$stage/device-clang.txt"
"$llvm_config" --version >"$stage/llvm-config.txt"
grep -q 'clang version 20\.1\.2' "$stage/host-clang.txt"
grep -q 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$stage/device-clang.txt"
sha256sum "$component"/{main.cpp,generation.cpp,app/k1-configuration.hpp,llvm-lds-reduction.cpp} \
    "$component"/bench/{k1-bench.cpp,k1-catalog-inputs.hpp,gfx942-row281-paired.sh} "$manifest" \
    >"$stage/component-files.sha256"

assemble() {
  local stem=$1
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$stem.s" -o "$stem.o"
  "$llvm/ld.lld" -shared --no-undefined "$stem.o" -o "$stem.hsaco"
  "$llvm/llvm-readobj" --notes "$stem.hsaco" >"$stem.notes"
}
symbol() {
  awk '/^    \.name:/ && !seen++ {print $2}' "$1"
}
"$llvm/llvm-readobj" --notes "$native" >"$stage/native.notes"
native_symbol=$(symbol "$stage/native.notes")

for lto in OFF ON; do
  folder="$stage/$lto"
  mkdir "$folder"
  variable="GENERATOR_$lto"
  generator=${!variable:-}
  if [[ -z $generator ]]; then
    cmake -S "$component" -B "$folder/build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_CXX_COMPILER="$cxx" -DTL_LLVM_CONFIG="$llvm_config" \
      -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
      -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
      -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_LLVM_K1_64BIT_TILE_ROUNDING=OFF -DTL_ENABLE_LLVM_LTO="$lto"
    cmake --build "$folder/build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
    generator="$folder/build/generator-llvm-ordinary"
  fi
  sha256sum "$generator" >"$folder/generator.sha256"
  config_base="k1-$tile-mfma16-$precision-k-k-depth$depth"
  yaml_command=("$generator" --emit-k1-yaml "$catalog" --target gfx942 --output "$folder/default.s"
                --launch-abi standalone-v3 --solution-index "$row")
  if [[ $row == 281 ]]; then
    "${yaml_command[@]}"
    "$generator" --emit-config "$config_base" --target gfx942 --output "$folder/default-repeat.s"
  else
    if "${yaml_command[@]}" >"$folder/catalog-rejection.log" 2>&1 || [[ -e $folder/default.s ]]; then
      printf 'Held catalog row %s unexpectedly emitted assembly\n' "$row" >&2
      exit 1
    fi
  fi
  for arm in "${arms[@]}"; do
    [[ $arm != default ]] || continue
    config="$config_base-paired-read128"
    [[ $arm == paired-read128 ]] || config+="-$arm"
    for suffix in '' '-repeat'; do
      "$generator" --emit-config "$config" --target gfx942 --output "$folder/$arm$suffix.s"
    done
  done
  for arm in "${arms[@]}"; do
    assemble "$folder/$arm"
    assemble "$folder/$arm-repeat"
    for suffix in s o hsaco; do
      cmp "$folder/$arm.$suffix" "$folder/$arm-repeat.$suffix"
    done
  done
  PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$component${PYTHONPATH:+:$PYTHONPATH}" \
    python3 - "$manifest" "$stage/native.notes" "$folder" "$lto" "${arms[@]}" <<'PY'
import csv
from hashlib import sha256
from pathlib import Path
import re
import sys

from test_k0_composition import metadata_contract

manifest, native_path, base, lto, *arms = sys.argv[1:]
folder = Path(base)
native = metadata_contract(Path(native_path).read_text())
keys = ("kernarg_segment_size", "kernarg_segment_align", "max_flat_workgroup_size", "wavefront_size")
def signature(note):
    return note["version"], note["args"], tuple(note["kernel"][key] for key in keys)
assert signature(native)[2] == ("144", "8", "256", "64")
assert native["version"] == 3 and len(native["args"]) == 29
with Path(manifest).open() as file:
    rows = [r for r in csv.DictReader(file, delimiter="\t") if r["lto"] == lto and r["arm"] in arms]
assert len(rows) == len(arms) and {r["arm"] for r in rows} == set(arms)
for r in rows:
    arm = r["arm"]
    for suffix, field in (("s", "assembly_sha256"), ("o", "object_sha256"), ("hsaco", "hsaco_sha256")):
        assert sha256((folder / f"{arm}.{suffix}").read_bytes()).hexdigest() == r[field]
    note = metadata_contract((folder / f"{arm}.notes").read_text())
    assert signature(note) == signature(native)
    assert note["kernel"]["group_segment_fixed_size"] == r["lds_bytes"]
    assert note["kernel"]["private_segment_fixed_size"] == "0"
    if arm != "default":
        body = (folder / f"{arm}.s").read_text()
        for opcode in ("ds_read_b128", "ds_write_b64", "s_waitcnt", "s_barrier"):
            assert re.search(rf"^\s*{opcode}\b", body, re.M), opcode
        assert re.search(r"^\s*\.amdhsa_user_sgpr_kernarg_preload_length 11\b", body, re.M)
print(f"artifact_verified\t{lto}")
PY
done

if [[ ${PREPARE_ONLY:-0} == 1 ]]; then
  printf 'preparation_complete\t%s\n' "$stage"
  exit 0
fi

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
  bench="$stage/k1-bench"
  "$cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
      -isystem "$runtime/include" -isystem "$hipblaslt/include" "$component/bench/k1-bench.cpp" \
      "${libs[@]}" -lhipblaslt -lamdhip64 -o "$bench"
fi
sha256sum "$bench" >"$stage/bench.sha256"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}

compare() {
  local action=$1 folder="$stage/$2"
  shift 2
  local args=() arm
  for arm in "${timed_arms[@]}"; do
    args+=("$folder/$arm.hsaco" "$(symbol "$folder/$arm.notes")")
  done
  "$bench" "$verify_mode" "$action" "$native" "$native_symbol" "${args[@]}" "$@"
}

for lto in OFF ON; do
  printf 'cohort\t%s\tverify\n' "$lto"
  compare verify "$lto" | tee "$stage/$lto/verify.tsv"
  grep -Fxq verification_complete "$stage/$lto/verify.tsv"
done
if [[ $mode == time ]]; then
  for lto in OFF ON; do
    compare time "$lto" "${WARMUPS:-6}" "${ROUNDS:-$rounds}" "${LAUNCHES:-20}" >"$stage/$lto/pending-time.tsv"
    grep -Fxq postverification_complete "$stage/$lto/pending-time.tsv"
  done
  for lto in OFF ON; do
    mv "$stage/$lto/pending-time.tsv" "$stage/$lto/time.tsv"
    printf 'cohort\t%s\ttime\n' "$lto"
    cat "$stage/$lto/time.tsv"
  done
fi
printf 'comparison_complete\t%s\n' "$stage"
