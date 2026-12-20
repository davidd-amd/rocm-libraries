#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

cache_value() {
    awk -v key="$2" -v fallback="${3-}" '
        index($0, key ":") == 1 { sub(/^[^=]*=/, ""); value=$0; ++n }
        END {
            if (n == 1) print value
            else if (n == 0 && fallback != "") print fallback
            else exit 1
        }
    ' "$1"
}

declare -a runs
declare -A generators builds
matrix=
if [[ $# == 2 && $1 == --staging-matrix ]]; then
    matrix=$(realpath -e "$2")
    declare -A expected_staging=(
        [scalar]=scalar [direct]=wide-transpose [b-only]=wide-lds-transpose [a-plus-b]=wide-lds-transpose
        [tensor-b-step]=scalar [tensor-b-depth]=scalar [tensor-ab-depth]=scalar
    )
    while IFS=$'\t' read -r arm mode build || [[ -n "$arm$mode$build" ]]; do
        [[ $arm == profile && $mode == lto && $build == build ]] && continue
        case $arm in
            scalar|direct|b-only|a-plus-b|tensor-b-step|tensor-b-depth|tensor-ab-depth) ;;
            *) fail "Unknown staging profile: $arm" ;;
        esac
        [[ $mode == off || $mode == on ]] || fail "Unknown LTO mode for $arm: $mode"
        key=$arm/$mode
        [[ -n $build && -z ${builds[$key]-} ]] || fail "Missing or duplicate build for $key"
        builds[$key]=$(realpath -e "$build")
    done < "$matrix"
    arms=(scalar direct b-only a-plus-b)
    for arm in tensor-b-step tensor-b-depth tensor-ab-depth; do
        if [[ -n ${builds[$arm/off]-} || -n ${builds[$arm/on]-} ]]; then arms+=("$arm"); fi
    done
    backend_opt=
    for arm in "${arms[@]}"; do
        for mode in off on; do
            key=$arm/$mode
            build=${builds[$key]-}
            [[ -n $build ]] || fail "Missing matrix build: $key"
            cache=$build/CMakeCache.txt
            [[ -f $cache ]] || fail "$key has no CMakeCache.txt: $build"
            [[ $(cache_value "$cache" TL_ENABLE_LLVM_LTO) == "${mode^^}" ]] ||
                fail "$key has the wrong TL_ENABLE_LLVM_LTO"
            [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_STAGING) == "${expected_staging[$arm]}" ]] ||
                fail "$key has the wrong TL_LLVM_GFX1250_K1_STAGING"
            cooperative=OFF
            if [[ $arm == a-plus-b ]]; then cooperative=ON; fi
            [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_COOPERATIVE_A OFF) == "$cooperative" ]] ||
                fail "$key has the wrong TL_LLVM_GFX1250_K1_COOPERATIVE_A"
            tensor=off
            if [[ $arm == tensor-* ]]; then tensor=${arm#tensor-}; fi
            [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_TENSOR_DMA off) == "$tensor" ]] ||
                fail "$key has the wrong TL_LLVM_GFX1250_K1_TENSOR_DMA"
            opt=$(cache_value "$cache" TL_LLVM_BACKEND_OPT_LEVEL) ||
                fail "$key has no TL_LLVM_BACKEND_OPT_LEVEL"
            if [[ -z $backend_opt ]]; then backend_opt=$opt; fi
            [[ $opt == "$backend_opt" ]] || fail "$key uses a different LLVM backend optimization level"
            generators[$key]=$build/generator-llvm-ordinary
            runs+=("$key")
        done
    done
elif [[ $# == 0 ]]; then
    : "${GENERATOR_LTO_OFF:?Set GENERATOR_LTO_OFF to the LTO-off generator-llvm-ordinary}"
    : "${GENERATOR_LTO_ON:?Set GENERATOR_LTO_ON to the LTO-on generator-llvm-ordinary}"
    runs=(off on)
    generators=([off]="$GENERATOR_LTO_OFF" [on]="$GENERATOR_LTO_ON")
else
    fail "Usage: $0 [--staging-matrix BUILDS.tsv]"
fi
for key in "${runs[@]}"; do
    [[ -x ${generators[$key]} ]] || fail "$key has no executable generator: ${generators[$key]}"
done

: "${ORIGINAL_HSACO:?Set ORIGINAL_HSACO to the pinned gfx1250 K/N HSS row 1 image}"
bench_dir=$(cd "$(dirname "$0")" && pwd)
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
host=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/gfx1250-gridbased-grouped.XXXXXX")
original=$(realpath -e "$ORIGINAL_HSACO")
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
printf 'Receipts in %s\n' "$out"
if [[ -n $matrix ]]; then
    cp -- "$original" "$out/original.hsaco"
    original=$out/original.hsaco
    cp -- "$matrix" "$out/builds.tsv"
    "$llvm/llvm-mc" --version > "$out/assembler.txt"
    "$llvm/ld.lld" --version > "$out/linker.txt"
fi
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
if [[ -n $matrix ]]; then
    sha256sum "$K1_BENCH" > "$out/runner.sha256"
fi

symbol() {
    awk '/^    \.name:/ {print $2; ++count} END {if (count != 1) exit 1}' "$1"
}
"$llvm/llvm-readobj" --notes "$original" > "$out/native.notes"
native_symbol=$(symbol "$out/native.notes")
for key in "${runs[@]}"; do
    generator=${generators[$key]}
    directory=$out/$key
    mkdir -p "$directory"
    if [[ -n $matrix ]]; then
        cache=${builds[$key]}/CMakeCache.txt
        sha256sum "$cache" > "$directory/cmake-cache.sha256"
        grep -E '^(CMAKE_(CXX_COMPILER|CXX_FLAGS|BUILD_TYPE|HOME_DIRECTORY):|TL_(ENABLE_LLVM_(ORDINARY|LDS_PILOT|LTO)|LLVM_))' \
            "$cache" > "$directory/build-settings.txt"
    fi
    for name in first repeat; do
        product="$directory/$name"
        "$generator" --emit-config k1-gfx1250-gridbased-kn-hss --target gfx1250 --output "$product.s"
        "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$product.s" -o "$product.o"
        "$llvm/ld.lld" -shared --no-undefined "$product.o" -o "$product.hsaco"
    done
    for type in s o hsaco; do cmp "$directory/first.$type" "$directory/repeat.$type"; done
    mv "$directory/first.hsaco" "$directory/llvm.hsaco"
    "$llvm/llvm-readobj" --notes "$directory/llvm.hsaco" > "$directory/llvm.notes"
    sha256sum "$generator" "$directory/llvm.hsaco" > "$directory/images.sha256"
    if [[ -n $matrix ]]; then
        fixed_lds=0
        case ${key%/*} in
            b-only) fixed_lds=2048 ;;
            a-plus-b) fixed_lds=4096 ;;
            tensor-b-step) fixed_lds=2048 ;;
            tensor-b-depth) fixed_lds=16384 ;;
            tensor-ab-depth) fixed_lds=32768 ;;
        esac
        grep -Eq "^[[:space:]]*\\.group_segment_fixed_size:[[:space:]]+$fixed_lds$" "$directory/llvm.notes" ||
            fail "$key generated an unexpected fixed LDS size"
        if [[ $key == direct/* ]]; then
            grep -Eq '^[[:space:]]*global_load_tr16_b128[[:space:]]' "$directory/first.s" ||
                fail "$key generated without the direct B transposing load"
        fi
        if [[ $key == tensor-*/* ]]; then
            copies=$(grep -Ec '^[[:space:]]*tensor_load_to_lds[[:space:]]' "$directory/first.s" || true)
            waits=$(grep -Ec '^[[:space:]]*s_wait_tensorcnt[[:space:]]' "$directory/first.s" || true)
            expected_copies=1
            if [[ $key == tensor-ab-depth/* ]]; then expected_copies=2; fi
            (( waits > 0 && copies == waits * expected_copies )) ||
                fail "$key generated without the expected Tensor DMA copies and waits"
        fi
    fi
done

verify_rows() {
    awk -F '\t' -v phase="$2" '
        $1 == phase {
            if (NF != 7 || $2 !~ /^(exact-k256|aligned-k1024|strided-edge-k513)$/ ||
                $3 !~ /^(packed|external)$/ || $4 !~ /^(native|llvm)$/ || seen[$2,$3,$4]++)
                bad=1
            ++n
        }
        END { if (bad || n != 12) exit 1 }
    ' "$1"
}

compare() {
    local key=$1 phase=$2 summary=$3 llvm_symbol
    shift 3
    llvm_symbol=$(symbol "$out/$key/llvm.notes")
    "$K1_BENCH" --gfx1250-gridbased-grouped "$phase" "$original" "$native_symbol" \
        "$out/$key/llvm.hsaco" "$llvm_symbol" "$@" > "$summary.partial"
    grep -Fqx verification_complete "$summary.partial" && verify_rows "$summary.partial" verified ||
        fail "$key has an incomplete verification receipt"
    if [[ $phase == time ]]; then
        grep -Fqx postverification_complete "$summary.partial" && verify_rows "$summary.partial" postverified ||
            fail "$key has an incomplete postverification receipt"
        [[ $(grep -c $'^sample\t' "$summary.partial") == $((8 * 10#$2)) ]] ||
            fail "$key has an incomplete timing receipt"
    fi
    mv "$summary.partial" "$summary"
}
for key in "${runs[@]}"; do compare "$key" verify "$out/$key/verify.tsv"; done
if [[ -n $matrix ]]; then
    printf '%s\n' "${runs[@]}" > "$out/verified-builds.txt"
fi
if [[ ${RUN_TIMING:-0} == 1 ]]; then
    rounds=${ROUNDS:-20}
    [[ $rounds =~ ^[0-9]+$ ]] || fail "ROUNDS must be an integer"
    if [[ -n $matrix ]]; then
        pending=$(mktemp -d "$out/.pending-timing.XXXXXX")
        trap 'rm -rf -- "$pending"' EXIT
        timing_root="$pending"
    else
        timing_root="$out"
    fi
    for key in "${runs[@]}"; do
        mkdir -p "$timing_root/$key"
        compare "$key" time "$timing_root/$key/time.tsv" "${WARMUPS:-6}" "$rounds" "${LAUNCHES_PER_SAMPLE:-20}"
    done
    if [[ -n $matrix ]]; then
        mv "$pending" "$out/timing"
        trap - EXIT
    fi
fi
