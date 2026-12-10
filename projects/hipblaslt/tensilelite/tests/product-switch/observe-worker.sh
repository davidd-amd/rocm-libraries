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
mode=${1:?off, on, near-miss, or error}
replay_root=${TL22_REPLAY_ROOT:?Run replay-switch.sh}
dir="$replay_root/workers/$mode"
mkdir -p "$dir/output"
rm -f "$dir/worker.json" "$dir/status"
opts=()
logic=${TL22_LOGIC_DIR:?Run replay-switch.sh}
pinned_logic=$logic
export PYTHONPATH="${TL22_HIPBLASLT_SOURCE:?Run replay-switch.sh}/tensilelite"
if [[ "$mode" != off ]]; then
    opts+=(--enable-new-codegen)
fi
if [[ "$mode" == on || "$mode" == error ]]; then
    export PYTHONPATH="$PYTHONPATH:${TL22_BINDING_PATH:-$replay_root/runs/on2/device-library/tensilelite-codegen/python}"
fi
if [[ "$mode" == near-miss ]]; then
    mkdir -p "$dir/logic"
    logic="$dir/logic"
    source=("$pinned_logic/"*.yaml)
    cp "${source[0]}" "$logic"
    printf '\n# TL-22 near miss: same parsed tuning, different source bytes\n' >>"$logic/$(basename "${source[0]}")"
fi
cd "$dir"
set +e
"$venv/bin/python" "$fixture/observe-worker.py" "$mode" "$PWD" \
    "$logic" "$PWD/output" HIP --architecture gfx950 --library-format msgpack --code-object-version 4 \
    --keep-build-tmp --no-enumerate --jobs 1 --verbose 2 --cxx-compiler "$fixture/amdclang++" \
    --c-compiler "$llvm/amdclang" --assembler "$llvm/amdclang++" \
    --offload-bundler "$llvm/clang-offload-bundler" "${opts[@]}" >cli.log 2>&1
status=$?
set -e
printf '%s\n' "$status" >status
if [[ "$mode" == error ]]; then
    test "$status" -ne 0 && grep -Eq 'RuntimeError: TL22_INJECTED_NATIVE_FAILURE' cli.log
    test ! -e worker.json
    ! grep -Eq 'provider=incumbent|INCUMBENT_MUST_NOT_RUN_FOR_ADMITTED_K0' cli.log
else
    test "$status" -eq 0
    test -s worker.json
fi
