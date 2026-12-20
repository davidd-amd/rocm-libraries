#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

layout=kn
benchmark=--gfx1250-gridbased
if [[ ${1-} == --kk ]]; then
    layout=kk
    benchmark+=-kk
    shift
fi
throughput=0
if [[ ${1-} == --throughput ]]; then
    benchmark+=-throughput
    throughput=1
    shift
else
    benchmark+=-grouped
fi
declare -Ar kk_images=(
    [kk-scalar/off]=a994d8d31e8243558229e5ed67a1f22f5921f393c51f66b4ec629f70508c3e25
    [kk-scalar/on]=d2a726ca848f0ff2b0dd251c218376b353d386dd5470e3fcd9747450e41bfd7f
    [kk-tensor-ab-depth-loop/off]=7a27e53738cd2875c8e0c8512f5205ecee883b4d03fef7bfb0209a2b23593dab
    [kk-tensor-ab-depth-loop/on]=f9e9f46ccbc3f34a0c75c7f3d0d5d8645ee7dad063cde58992ec153025b3bc0d
    [kk-tensor-ab-depth-overlap/off]=93c256930d27ea6597d73380f27fd9c4916bebc01abb249a86ff245e04d8f862
    [kk-tensor-ab-depth-overlap/on]=9dc58360246596db5955bbcf9dc62be7891f257961f7107b0af37819a439483e
)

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
        [tensor-b-step]=scalar [tensor-b-depth]=scalar [tensor-ab-depth]=scalar [tensor-ab-depth-loop]=scalar
        [tensor-ab-depth-overlap]=scalar
        [kk-scalar]=scalar [kk-tensor-ab-depth-loop]=scalar [kk-tensor-ab-depth-overlap]=scalar
    )
    while IFS=$'\t' read -r arm mode build || [[ -n "$arm$mode$build" ]]; do
        [[ $arm == profile && $mode == lto && $build == build ]] && continue
        case $layout/$arm in
            kn/scalar|kn/direct|kn/b-only|kn/a-plus-b|kn/tensor-b-step|kn/tensor-b-depth|kn/tensor-ab-depth|\
            kn/tensor-ab-depth-loop|kn/tensor-ab-depth-overlap|kk/kk-scalar|kk/kk-tensor-ab-depth-loop|kk/kk-tensor-ab-depth-overlap) ;;
            *) fail "Unknown staging profile: $arm for $layout" ;;
        esac
        [[ $mode == off || $mode == on ]] || fail "Unknown LTO mode for $arm: $mode"
        key=$arm/$mode
        [[ -n $build && -z ${builds[$key]-} ]] || fail "Missing or duplicate build for $key"
        builds[$key]=$(realpath -e "$build")
    done < "$matrix"
    if [[ $layout == kk ]]; then
        arms=(kk-scalar)
        optional_arms=(kk-tensor-ab-depth-loop kk-tensor-ab-depth-overlap)
        tensor_option=TL_LLVM_GFX1250_K1_KK_TENSOR_DMA
        tensor_prefix=kk-tensor-
    else
        arms=(scalar direct b-only a-plus-b)
        optional_arms=(tensor-b-step tensor-b-depth tensor-ab-depth tensor-ab-depth-loop tensor-ab-depth-overlap)
        tensor_option=TL_LLVM_GFX1250_K1_TENSOR_DMA
        tensor_prefix=tensor-
    fi
    for arm in "${optional_arms[@]}"; do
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
            if [[ $arm == "$tensor_prefix"* ]]; then tensor=${arm#"$tensor_prefix"}; fi
            [[ $(cache_value "$cache" "$tensor_option" off) == "$tensor" ]] || fail "$key has the wrong $tensor_option"
            opt=$(cache_value "$cache" TL_LLVM_BACKEND_OPT_LEVEL) ||
                fail "$key has no TL_LLVM_BACKEND_OPT_LEVEL"
            if [[ -z $backend_opt ]]; then backend_opt=$opt; fi
            [[ $opt == "$backend_opt" ]] || fail "$key uses a different LLVM backend optimization level"
            generators[$key]=$build/generator-llvm-ordinary
            runs+=("$key")
        done
    done
elif [[ $# == 0 ]]; then
    [[ $layout == kn ]] || fail "The K/K comparison requires --staging-matrix with labeled LTO builds"
    : "${GENERATOR_LTO_OFF:?Set GENERATOR_LTO_OFF to the LTO-off generator-llvm-ordinary}"
    : "${GENERATOR_LTO_ON:?Set GENERATOR_LTO_ON to the LTO-on generator-llvm-ordinary}"
    runs=(off on)
    generators=([off]="$GENERATOR_LTO_OFF" [on]="$GENERATOR_LTO_ON")
else
    fail "Usage: $0 [--kk] [--throughput] [--staging-matrix BUILDS.tsv]"
fi
for key in "${runs[@]}"; do
    [[ -x ${generators[$key]} ]] || fail "$key has no executable generator: ${generators[$key]}"
done

: "${ORIGINAL_HSACO:?Set ORIGINAL_HSACO to the pinned gfx1250 HSS row 1 image for the selected layout}"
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
native_digest=eafdb804d742e278f67f9c91801b2646e1e5ed2d345c74f6b0807c971c4a80cc
if [[ $layout == kk ]]; then native_digest=04d008dbaa2a95d5c8b2dc6cfcf0118e20ceeb36224769221202763d9ddc99bf; fi
printf '%s  %s\n' "$native_digest" "$original" > "$out/expected-native.sha256"
sha256sum --check "$out/expected-native.sha256" || fail "Original image is not the pinned $layout HSS row 1"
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
        "$generator" --emit-config "k1-gfx1250-gridbased-$layout-hss" --target gfx1250 --output "$product.s"
        "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$product.s" -o "$product.o"
        "$llvm/ld.lld" -shared --no-undefined "$product.o" -o "$product.hsaco"
    done
    for type in s o hsaco; do cmp "$directory/first.$type" "$directory/repeat.$type"; done
    mv "$directory/first.hsaco" "$directory/llvm.hsaco"
    "$llvm/llvm-readobj" --notes "$directory/llvm.hsaco" > "$directory/llvm.notes"
    sha256sum "$generator" "$directory/llvm.hsaco" > "$directory/images.sha256"
    read -r image_digest _ < <(sha256sum "$directory/llvm.hsaco")
    if [[ $layout == kk ]]; then
        [[ $image_digest == "${kk_images[$key]}" ]] || fail "$key does not match the verified K/K image"
    else
        for kk_digest in "${kk_images[@]}"; do
            [[ $image_digest != "$kk_digest" ]] || fail "$key generated a K/K image for the K/N campaign"
        done
    fi
    if [[ -n $matrix ]]; then
        fixed_lds=0
        case ${key%/*} in
            b-only) fixed_lds=2048 ;;
            a-plus-b) fixed_lds=4096 ;;
            tensor-b-step) fixed_lds=2048 ;;
            tensor-b-depth) fixed_lds=16384 ;;
            tensor-ab-depth|tensor-ab-depth-loop|kk-tensor-ab-depth-loop) fixed_lds=32768 ;;
            tensor-ab-depth-overlap|kk-tensor-ab-depth-overlap) fixed_lds=65536 ;;
        esac
        grep -Eq "^[[:space:]]*\\.group_segment_fixed_size:[[:space:]]+$fixed_lds$" "$directory/llvm.notes" ||
            fail "$key generated an unexpected fixed LDS size"
        if [[ $key == direct/* ]]; then
            grep -Eq '^[[:space:]]*global_load_tr16_b128[[:space:]]' "$directory/first.s" ||
                fail "$key generated without the direct B transposing load"
        fi
        if [[ $key == tensor-*/* || $key == kk-tensor-*/* ]]; then
            copies=$(grep -Ec '^[[:space:]]*tensor_load_to_lds[[:space:]]' "$directory/first.s" || true)
            waits=$(grep -Ec '^[[:space:]]*s_wait_tensorcnt[[:space:]]' "$directory/first.s" || true)
            expected_copies=1
            case $key in tensor-ab-depth/*|tensor-ab-depth-loop/*|tensor-ab-depth-overlap/*|kk-tensor-*/*) expected_copies=2 ;; esac
            (( waits > 0 && copies == waits * expected_copies )) ||
                fail "$key generated without the expected Tensor DMA copies and waits"
        fi
    fi
done

verify_rows() {
    awk -F '\t' -v phase="$2" -v throughput="$throughput" -v layout="$layout" '
        $1 == phase {
            if (NF != 7 ||
                $3 !~ /^(packed|external)$/ || $4 !~ /^(native|llvm)$/ || seen[$2,$3,$4]++)
                bad=1
            if (throughput) {
                if ($2 != "throughput-k1024-192-wg" || $5 != 2 || $6 != 192 || $7 != 196608)
                    bad=1
            } else if ($2 == "device-alpha-k256") {
                if (layout != "kk" || $5 != 2 || $6 != 2 || $7 != 2048)
                    bad=1
            } else if ($2 !~ /^(exact-k256|aligned-k1024|strided-edge-k513)$/)
                bad=1
            ++n
        }
        END { if (bad || n != (throughput ? 4 : layout == "kk" ? 16 : 12)) exit 1 }
    ' "$1"
}

verify_throughput_samples() {
    LC_ALL=C awk -F '\t' -v rounds="$2" '
        $1 == "sample" {
            if (NF != 7 || $2 != "throughput-k1024-192-wg" ||
                $3 !~ /^(packed|external)$/ || $4 !~ /^(0|[1-9][0-9]*)$/ || $4 >= rounds ||
                $5 !~ /^[01]$/ || $6 != (($4+$5)%2 ? "llvm" : "native") || seen[$3,$4,$5]++ ||
                $7 !~ /^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$/ || $7 <= 0)
                bad=1
            ++n
        }
        END { if (bad || rounds < 2 || rounds % 2 || n != 4 * rounds) exit 1 }
    ' "$1"
}

summarize_throughput() {
    awk -F '\t' '$1 == "sample" { print $3, $6, $7 }' "$1" |
        LC_ALL=C sort -k1,1 -k2,2 -k3,3g |
        LC_ALL=C awk '
            function emit( middle, median) {
                if (!n) return
                middle = int(n / 2)
                median = n % 2 ? elapsed[middle+1] : (elapsed[middle] + elapsed[middle+1]) / 2
                printf "%s\t%s\t%.9g\t%.9g\n", route, arm, median, (2 * 196608 * 1024) / (1e6 * median)
            }
            BEGIN { print "route\tarm\tmedian_us\tmedian_tflops" }
            $1 != route || $2 != arm { emit(); route = $1; arm = $2; n = 0 }
            { elapsed[++n] = $3 }
            END { emit() }
        '
}

compare() {
    local key=$1 phase=$2 summary=$3 llvm_symbol
    shift 3
    llvm_symbol=$(symbol "$out/$key/llvm.notes")
    "$K1_BENCH" "$benchmark" "$phase" "$original" "$native_symbol" \
        "$out/$key/llvm.hsaco" "$llvm_symbol" "$@" > "$summary.partial"
    grep -Fqx verification_complete "$summary.partial" && verify_rows "$summary.partial" verified ||
        fail "$key has an incomplete verification receipt"
    if [[ $phase == time ]]; then
        grep -Fqx postverification_complete "$summary.partial" && verify_rows "$summary.partial" postverified ||
            fail "$key has an incomplete postverification receipt"
        if (( throughput )); then
            verify_throughput_samples "$summary.partial" "$((10#$2))" ||
                fail "$key has an incomplete or unbalanced throughput timing receipt"
        else
            [[ $(grep -c $'^sample\t' "$summary.partial") == $((8 * 10#$2)) ]] ||
                fail "$key has an incomplete timing receipt"
        fi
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
    if [[ -n $matrix ]] || (( throughput )); then
        pending=$(mktemp -d "$out/.pending-timing.XXXXXX")
        trap 'rm -rf -- "$pending"' EXIT
        timing_root="$pending"
    else
        timing_root="$out"
    fi
    for key in "${runs[@]}"; do
        mkdir -p "$timing_root/$key"
        compare "$key" time "$timing_root/$key/time.tsv" "${WARMUPS:-6}" "$rounds" "${LAUNCHES_PER_SAMPLE:-20}"
        if (( throughput )); then
            summarize_throughput "$timing_root/$key/time.tsv" > "$timing_root/$key/throughput.tsv"
        fi
    done
    if [[ -n $matrix ]] || (( throughput )); then
        mv "$pending" "$out/timing"
        trap - EXIT
    fi
fi
