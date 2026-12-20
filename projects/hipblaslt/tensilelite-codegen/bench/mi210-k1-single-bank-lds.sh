#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

mode=${1:-verify}
write64=${WRITE64:-0}
wide_a=${WIDE_A:-0}
k_major_b=${K_MAJOR_B:-0}
paired_read128=${PAIRED_READ128:-0}
paired_offset32=${PAIRED_OFFSET32:-0}
unrolled_offset32=${UNROLL_OFFSET32:-0}
fragment_phi=${FRAGMENT_PHI:-0}
rotate_queue=${ROTATE_QUEUE:-0}
if [[ $write64 != 0 && $write64 != 1 ]]; then
  printf 'WRITE64 must be 0 or 1\n' >&2
  exit 2
fi
if [[ $wide_a != 0 && $wide_a != 1 ]]; then
  printf 'WIDE_A must be 0 or 1\n' >&2
  exit 2
fi
if [[ $k_major_b != 0 && $k_major_b != 1 ]]; then
  printf 'K_MAJOR_B must be 0 or 1\n' >&2
  exit 2
fi
if [[ $paired_read128 != 0 && $paired_read128 != 1 ]]; then
  printf 'PAIRED_READ128 must be 0 or 1\n' >&2
  exit 2
fi
if [[ $paired_offset32 != 0 && $paired_offset32 != 1 ]]; then
  printf 'PAIRED_OFFSET32 must be 0 or 1\n' >&2
  exit 2
fi
if [[ $unrolled_offset32 != 0 && $unrolled_offset32 != 1 ]]; then
  printf 'UNROLL_OFFSET32 must be 0 or 1\n' >&2
  exit 2
fi
if [[ $fragment_phi != 0 && $fragment_phi != 1 ]]; then
  printf 'FRAGMENT_PHI must be 0 or 1\n' >&2
  exit 2
fi
if [[ $rotate_queue != 0 && $rotate_queue != 1 ]]; then
  printf 'ROTATE_QUEUE must be 0 or 1\n' >&2
  exit 2
fi
if (( write64 + wide_a + k_major_b + paired_read128 + paired_offset32 + unrolled_offset32 + fragment_phi + rotate_queue > 1 )); then
  printf 'Select one comparison option at a time.\n' >&2
  exit 2
fi
arms=(default single-bank)
benchmark_variant=single-bank-lds
rounds=18
if [[ $write64 == 1 ]]; then
  arms+=(write64)
  benchmark_variant=single-bank-lds-write64
  rounds=12
elif [[ $wide_a == 1 ]]; then
  arms=(default write64 wide-a)
  benchmark_variant=single-bank-lds-wide-a
  rounds=12
elif [[ $k_major_b == 1 ]]; then
  arms=(default wide-a k-major-b)
  benchmark_variant=single-bank-lds-k-major-b
  rounds=12
elif [[ $paired_read128 == 1 ]]; then
  arms=(default k-major-b paired-read128)
  benchmark_variant=single-bank-lds-paired-read128
  rounds=12
elif [[ $paired_offset32 == 1 ]]; then
  arms=(default paired-read128 paired-offset32)
  benchmark_variant=single-bank-lds-paired-offset32
  rounds=12
elif [[ $unrolled_offset32 == 1 ]]; then
  arms=(default paired-offset32 unrolled-offset32)
  benchmark_variant=single-bank-lds-unrolled-offset32
  rounds=12
elif [[ $fragment_phi == 1 ]]; then
  arms=(default unrolled-offset32 fragment-phi)
  benchmark_variant=single-bank-lds-fragment-phi
  rounds=12
elif [[ $rotate_queue == 1 ]]; then
  arms=(default fragment-phi rotate-queue)
  benchmark_variant=single-bank-lds-rotate-queue
  rounds=12
fi
if [[ $# -gt 1 || ($mode != verify && $mode != time) ]]; then
  printf 'Usage: %s [verify|time]\n' "$0" >&2
  exit 2
fi
: "${ORIGINAL_128X16:?Set ORIGINAL_128X16 to the pinned compact HHS row-123 image}"
: "${ORIGINAL_16X128:?Set ORIGINAL_16X128 to the pinned compact HHS row-170 image}"
original_128=$(realpath "$ORIGINAL_128X16")
original_16=$(realpath "$ORIGINAL_16X128")
component=$(realpath "${COMPONENT:-$(dirname "$0")/..}")
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
hipblaslt=${HIPBLASLT_ROOT:-"$runtime"}
llvm=${LLVM_BIN:-"$sdk/lib/llvm/bin"}
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64:$hipblaslt/lib:$hipblaslt/lib64:$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
out=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/mi210-k1-single-bank-lds.XXXXXX")
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
source_path=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HHS_BH_GG.yaml
catalog="$out/catalog.yaml"
if [[ -n ${PINNED_CATALOG:-} ]]; then
  cp "$PINNED_CATALOG" "$catalog"
else
  git -C "$component" show "$pin:$source_path" >"$catalog"
fi
printf 'output\t%s\n' "$out"
if [[ $write64 == 1 ]]; then
  printf 'comparison_variant\twrite64\n'
elif [[ $wide_a == 1 ]]; then
  printf 'comparison_variant\twide-a\n'
elif [[ $k_major_b == 1 ]]; then
  printf 'comparison_variant\tk-major-b\n'
elif [[ $paired_read128 == 1 ]]; then
  printf 'comparison_variant\tpaired-read128\n'
elif [[ $paired_offset32 == 1 ]]; then
  printf 'comparison_variant\tpaired-offset32\n'
elif [[ $unrolled_offset32 == 1 ]]; then
  printf 'comparison_variant\tunrolled-offset32\n'
elif [[ $fragment_phi == 1 ]]; then
  printf 'comparison_variant\tfragment-phi\n'
elif [[ $rotate_queue == 1 ]]; then
  printf 'comparison_variant\trotate-queue\n'
fi
printf 'source\t%s\t%s\n128x16\t123\t0uTnqGnL8KbM\n16x128\t170\t0uTnqGnLjDXw\n' \
  "$pin" "$source_path" >"$out/source.tsv"
printf '%s  %s\n' \
  b49221e0a3533d871d3a3ab9b564681b960ca6ebf3083c63c64a0dc72d233666 "$catalog" \
  5f9f52e23104493945794763cfbe1dfe1e95833fb6fec4b0218d3a42a9280c56 "$original_128" \
  ec701eb128d836f2c9a5d28bf1e0d60fe09104d265d6f3e686bd6cdef9807f30 "$original_16" >"$out/inputs.sha256"
sha256sum --check "$out/inputs.sha256"
sha256sum "$component"/{main.cpp,generation.cpp,generation.hpp,llvm-lds-reduction.cpp,app/k0-yaml.cpp,app/k1-configuration.hpp,app/ordinary-lds-layout.hpp} \
  "$component"/bench/{k1-bench.cpp,k1-catalog-inputs.hpp,mi210-k1-single-bank-lds.sh,mi210-k1-single-bank-lds.tsv} \
  >"$out/component-files.sha256"
"$host_cxx" --version | tee "$out/host-clang.txt"
grep -Eq 'clang version 20\.1\.2' "$out/host-clang.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
"$llvm_config" --version >"$out/llvm-config.txt"

assemble() {
  local stem=$1
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$stem.s" -o "$stem.o"
  "$llvm/ld.lld" -shared --no-undefined "$stem.o" -o "$stem.hsaco"
}
kernel_symbol() {
  awk '/^    \.name:/ && !seen++ { print $2 }' "$1"
}
declare -A native=([128x16]="$original_128" [16x128]="$original_16")
declare -A rows=([128x16]=123 [16x128]=170)
for tile in "${!native[@]}"; do
  "$llvm/llvm-readobj" --notes "${native[$tile]}" >"$out/$tile-native.notes"
done

for lto in OFF ON; do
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
  sha256sum "$generator" >"$out/generator-$lto.sha256"
  "$generator" --inspect-k1-yaml "$catalog" >"$out/inspection-$lto.json"
  for tile in 128x16 16x128; do
    row=${rows[$tile]}
    folder="$out/$tile-$lto"
    mkdir "$folder"
    configuration="k1-$tile-mfma16-k-k-hhs-compact-depth64"
    "$generator" --emit-k1-yaml "$catalog" --output "$folder/default.s" --launch-abi standalone-v3-104 --solution-index "$row"
    "$generator" --emit-config "$configuration" --target gfx90a --output "$folder/default-repeat.s"
    for arm in "${arms[@]:1}"; do
      case "$arm" in
        single-bank) suffix=lds1 ;;
        write64) suffix=lds1-write64 ;;
        wide-a) suffix=lds1-write64-wide-a ;;
        k-major-b) suffix=lds1-wide-ab-k-major-b ;;
        paired-read128) suffix=lds1-paired-read128 ;;
        paired-offset32) suffix=lds1-paired-read128-offset32 ;;
        unrolled-offset32) suffix=lds1-paired-read128-offset32-unroll ;;
        fragment-phi) suffix=lds1-paired-read128-offset32-unroll-phi ;;
        rotate-queue) suffix=lds1-paired-read128-offset32-unroll-phi-rotate ;;
      esac
      "$generator" --emit-config "$configuration-$suffix" --target gfx90a --output "$folder/$arm.s"
      "$generator" --emit-config "$configuration-$suffix" --target gfx90a --output "$folder/$arm-repeat.s"
    done
    for arm in "${arms[@]}"; do
      assemble "$folder/$arm"
      assemble "$folder/$arm-repeat"
      for suffix in s o hsaco; do
        cmp "$folder/$arm.$suffix" "$folder/$arm-repeat.$suffix"
      done
      "$llvm/llvm-readobj" --notes "$folder/$arm.hsaco" >"$folder/$arm.notes"
    done
    PYTHONPATH="$component${PYTHONPATH:+:$PYTHONPATH}" PYTHONDONTWRITEBYTECODE=1 \
    python3 - "$component/bench/mi210-k1-single-bank-lds.tsv" "$folder" "$out/$tile-native.notes" \
      "$out/inspection-$lto.json" "$row" "$configuration" "$tile" "$lto" "${arms[@]}" <<'PY'
import csv
from hashlib import sha256
import json
import re
from pathlib import Path
import sys

from test_k0_composition import metadata_contract

manifest, folder, native, inspection, row, config, tile, lto, *expected_arms = sys.argv[1:]
folder = Path(folder)
selected, = [s for s in json.loads(Path(inspection).read_text())["solutions"] if s["solution_index"] == int(row)]
assert (selected["status"], selected["configuration"], selected["launch_abi"]) == (
    "accepted", config, "standalone-v3-104"), selected
native = metadata_contract(Path(native).read_text())
fields = ("kernarg_segment_size", "kernarg_segment_align", "max_flat_workgroup_size", "wavefront_size")

def layout(note):
    return note["version"], note["args"], tuple(note["kernel"][name] for name in fields)

assert layout(native)[2] == ("104", "8", "256", "64") and len(native["args"]) == 22
assert native["version"] == 3 and native["kernel"]["group_segment_fixed_size"] == "23040"
arms = set()
with Path(manifest).open() as records:
    for artifact in csv.DictReader(records, delimiter="\t"):
        if (artifact["tile"], artifact["lto"]) != (tile, lto):
            continue
        arm = artifact["arm"]
        if arm not in expected_arms:
            continue
        assert arm not in arms, (tile, lto, arm)
        arms.add(arm)
        for suffix, column in (("s", "assembly"), ("o", "object"), ("hsaco", "hsaco")):
            path = folder / f"{arm}.{suffix}"
            assert sha256(path.read_bytes()).hexdigest() == artifact[f"{column}_sha256"], path
        candidate = metadata_contract((folder / f"{arm}.notes").read_text())
        assert layout(native) == layout(candidate), (tile, lto, arm, candidate)
        assert candidate["kernel"]["group_segment_fixed_size"] == artifact["lds_bytes"]
        if arm in ("k-major-b", "paired-read128", "paired-offset32", "unrolled-offset32", "fragment-phi", "rotate-queue"):
            asm = (folder / f"{arm}.s").read_text()
            read_width = 64 if arm == "k-major-b" else 128
            assert re.search(rf"^\s*ds_read_b{read_width}\b", asm, re.M)
            assert re.search(r"^\s*ds_write_b64\b", asm, re.M)
            assert not re.search(r"^\s*ds_(?:read_u16|write_b16)", asm, re.M)
            assert candidate["kernel"]["private_segment_fixed_size"] == "0"
            if read_width == 128:
                assert not re.search(r"^\s*ds_read_b64\b", asm, re.M)
            if arm == "paired-read128" and "k-major-b" in expected_arms:
                k_major_lds = metadata_contract((folder / "k-major-b.notes").read_text())["kernel"]["group_segment_fixed_size"]
                added_lds = 1024 if tile == "128x16" else 128
                assert int(artifact["lds_bytes"]) == int(k_major_lds) + added_lds
            if arm in ("paired-offset32", "unrolled-offset32", "fragment-phi", "rotate-queue"):
                control = {"paired-offset32": "paired-read128", "unrolled-offset32": "paired-offset32",
                           "fragment-phi": "unrolled-offset32", "rotate-queue": "fragment-phi"}[arm]
                if control in expected_arms:
                    control_note = metadata_contract((folder / f"{control}.notes").read_text())
                    assert artifact["lds_bytes"] == control_note["kernel"]["group_segment_fixed_size"]
                    if arm == "fragment-phi":
                        assert int(candidate["kernel"]["vgpr_count"]) == int(control_note["kernel"]["vgpr_count"]) - 8
                if arm == "rotate-queue":
                    assert len(re.findall(r"^\s*s_barrier\b", asm, re.M)) == 8
                expected_stores = 2 if arm == "paired-offset32" else 8
                assert len(re.findall(r"^\s*global_store_short\b", asm, re.M)) == expected_stores
                assert re.search(r"^\s*global_load_dwordx2\s+v\[\d+:\d+\],\s*v\d+,\s*s\[", asm, re.M)
                assert re.search(r"^\s*global_load_dwordx2\s+v\[\d+:\d+\],\s*v\[\d+:\d+\],\s*off", asm, re.M)
assert arms == set(expected_arms)
print(f"artifact_verified\t{tile}\t{lto}")
PY
  done
done

if [[ ${PREPARE_ONLY:-0} == 1 ]]; then
  printf 'preparation_complete\t%s\n' "$out"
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
  bench="$out/k1-bench"
  "$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
    -isystem "$runtime/include" -isystem "$hipblaslt/include" "$component/bench/k1-bench.cpp" \
    "${libs[@]}" -lhipblaslt -lamdhip64 -o "$bench"
fi
sha256sum "$bench" >"$out/bench.sha256"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}

compare() {
  local action=$1 tile=$2 lto=$3 native_symbol arm symbol folder
  shift 3
  folder="$out/$tile-$lto"
  native_symbol=$(kernel_symbol "$out/$tile-native.notes")
  test -n "$native_symbol"
  printf 'cohort\t%s\t%s\t%s\n' "$tile" "$lto" "$action"
  local images=("${native[$tile]}" "$native_symbol")
  for arm in "${arms[@]}"; do
    symbol=$(kernel_symbol "$folder/$arm.notes")
    test -n "$symbol"
    images+=("$folder/$arm.hsaco" "$symbol")
  done
  "$bench" "--gfx90a-$benchmark_variant-$tile" "$action" "${images[@]}" "$@" \
    | tee "$folder/$action.tsv"
  grep -Fx verification_complete "$folder/$action.tsv" >/dev/null
  if [[ $action == time ]]; then
    grep -Fx postverification_complete "$folder/time.tsv" >/dev/null
  fi
}
for tile in 128x16 16x128; do
  for lto in OFF ON; do
    compare verify "$tile" "$lto"
  done
done
if [[ $mode == time ]]; then
  for tile in 128x16 16x128; do
    for lto in OFF ON; do
      compare time "$tile" "$lto" "${WARMUPS:-6}" "${ROUNDS:-$rounds}" "${LAUNCHES:-20}"
    done
  done
fi
printf 'comparison_complete\t%s\n' "$out"
