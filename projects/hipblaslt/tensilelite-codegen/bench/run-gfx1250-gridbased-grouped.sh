#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

: "${ORIGINAL_HSACO:?Set ORIGINAL_HSACO to the pinned gfx1250 K/N HSS row 1 image}"
: "${GENERATOR_LTO_OFF:?Set GENERATOR_LTO_OFF to the LTO-off generator-llvm-ordinary}"
: "${GENERATOR_LTO_ON:?Set GENERATOR_LTO_ON to the LTO-on generator-llvm-ordinary}"
bench_dir=$(cd "$(dirname "$0")" && pwd)
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
host=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/gfx1250-gridbased-grouped.XXXXXX")
original=$(realpath "$ORIGINAL_HSACO")
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
printf 'Receipts in %s\n' "$out"
printf 'eafdb804d742e278f67f9c91801b2646e1e5ed2d345c74f6b0807c971c4a80cc  %s\n' "$original" > "$out/expected-native.sha256"
sha256sum --check "$out/expected-native.sha256"
"$host" --version > "$out/host-compiler.txt"
"$llvm/clang++" --version > "$out/device-compiler.txt"
git -C "$bench_dir" rev-parse HEAD > "$out/component-commit.txt"

if [[ -z ${K1_BENCH:-} ]]; then
    "$host" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
        -isystem "$rocm/include" "$bench_dir/k1-bench.cpp" \
        -L"$rocm/lib" -L"$rocm/lib64" -lhipblaslt -lamdhip64 -o "$out/k1-bench"
    K1_BENCH="$out/k1-bench"
fi

symbol() {
    awk '/^    \.name:/ {print $2; ++count} END {if (count != 1) exit 1}' "$1"
}
"$llvm/llvm-readobj" --notes "$original" > "$out/native.notes"
native_symbol=$(symbol "$out/native.notes")
for mode in off on; do
    generator=$GENERATOR_LTO_OFF
    if [[ $mode == on ]]; then generator=$GENERATOR_LTO_ON; fi
    mkdir "$out/$mode"
    for name in first repeat; do
        product="$out/$mode/$name"
        "$generator" --emit-config k1-gfx1250-gridbased-kn-hss --target gfx1250 --output "$product.s"
        "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$product.s" -o "$product.o"
        "$llvm/ld.lld" -shared --no-undefined "$product.o" -o "$product.hsaco"
    done
    for type in s o hsaco; do cmp "$out/$mode/first.$type" "$out/$mode/repeat.$type"; done
    mv "$out/$mode/first.hsaco" "$out/$mode/llvm.hsaco"
    "$llvm/llvm-readobj" --notes "$out/$mode/llvm.hsaco" > "$out/$mode/llvm.notes"
    sha256sum "$generator" "$out/$mode/llvm.hsaco" > "$out/$mode/images.sha256"
done

compare() {
    local mode=$1 phase=$2 llvm_symbol summary
    shift 2
    llvm_symbol=$(symbol "$out/$mode/llvm.notes")
    summary="$out/$mode/$phase.tsv"
    "$K1_BENCH" --gfx1250-gridbased-grouped "$phase" "$original" "$native_symbol" \
        "$out/$mode/llvm.hsaco" "$llvm_symbol" "$@" > "$summary.partial"
    grep -Fqx verification_complete "$summary.partial"
    [[ $(grep -c '^verified' "$summary.partial") == 12 ]]
    if [[ $phase == time ]]; then
        grep -Fqx postverification_complete "$summary.partial"
        [[ $(grep -c '^postverified' "$summary.partial") == 12 ]]
        [[ $(grep -c $'^sample\t' "$summary.partial") == $((8 * $2)) ]]
    fi
    mv "$summary.partial" "$summary"
}
for mode in off on; do compare "$mode" verify; done
if [[ ${RUN_TIMING:-0} == 1 ]]; then
    for mode in off on; do
        compare "$mode" time "${WARMUPS:-6}" "${ROUNDS:-20}" "${LAUNCHES_PER_SAMPLE:-20}"
    done
fi
