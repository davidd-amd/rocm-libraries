#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

fixture=$(cd "$(dirname "$0")" && pwd)
stage=${TL22_STAGE:?Run replay-switch.sh}
sdk="$stage/rocm-root/opt/rocm-7.2.4"
venv="$stage/replay-venv"
llvm="$sdk/lib/llvm/bin"
export ROCM_PATH="$sdk" PATH="$llvm:$sdk/bin:/usr/bin:/bin" LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib"
export PYTHONDONTWRITEBYTECODE=1 PYTHONHASHSEED=0 LC_ALL=C TENSILE_DISABLE_HELPER_CACHE=1

name=${1:?run name}
mode=${2:-DEFAULT}
comments=${3:-OFF}
logic=${TL22_LOGIC_DIR:?Run replay-switch.sh}
replay_root=${TL22_REPLAY_ROOT:?Run replay-switch.sh}
dir="$replay_root/runs/$name"
mkdir -p "$dir"
mode_args=()
mode_args+=("-DTL22_HIPBLASLT_SOURCE=${TL22_HIPBLASLT_SOURCE:?Run replay-switch.sh}")
[[ "$mode" == DEFAULT ]] || mode_args+=("-DTENSILELITE_ENABLE_NEW_CODEGEN=$mode")
check_args=()
if [[ -v TL22_SWITCH_COMPARATOR ]]; then
    case "$name" in
        off2) evidence=off ;;
        on2) evidence=on ;;
        rollback2) evidence=rollback_off ;;
        *) evidence= ;;
    esac
    if [[ -n "$evidence" ]]; then
        check_args=("-DTL22_SWITCH_COMPARATOR=$TL22_SWITCH_COMPARATOR"
            "-DTL22_REPLAY_ROOT=$replay_root" "-DTL22_SWITCH_MODE=$evidence")
    fi
fi
cmake=${TL_CMAKE:-/usr/bin/cmake}
"$cmake" -S "$fixture" -B "$dir" -G Ninja \
    "${mode_args[@]}" "${check_args[@]}" "-DTENSILELITE_ENABLE_ASM_COMMENTS=$comments" \
    "-DTL22_LOGIC_DIR=$logic" "-DTL22_SDK=$sdk" \
    "-DCMAKE_CXX_COMPILER=$fixture/amdclang++" \
    "-DPython_EXECUTABLE=$venv/bin/python" "-DPython3_EXECUTABLE=$venv/bin/python" \
    "-Dnanobind_DIR=$venv/lib/python3.12/site-packages/nanobind/cmake" > "$dir/config.log" 2>&1
"$cmake" --build "$dir" --target tensilelite-device-libraries --parallel 4 > "$dir/build.log" 2>&1
