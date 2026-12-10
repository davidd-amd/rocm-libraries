#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

if [[ $# != 2 ]]; then
    printf 'usage: %s STAGED_WRITER_PROFILE NEW_OUTPUT\n' "$0" >&2
    exit 2
fi
fixture=$(cd "$(dirname "$0")" && pwd -P)
checkout=$(git -C "$fixture" rev-parse --show-toplevel)
stage=$(cd "$1" && pwd -P)
mkdir "$2"
output=$(cd "$2" && pwd -P)
sdk="$stage/rocm-root/opt/rocm-7.2.4"

export TL22_HIPBLASLT_SOURCE="$checkout/projects/hipblaslt" TL22_STAGE="$stage"
export TL22_REPLAY_ROOT="$output" TL22_LOGIC_DIR="$output/logic"
export TL22_BINDING_PATH="$output/runs/on2/device-library/tensilelite-codegen/python"
export TL22_SWITCH_COMPARATOR="$output/compare-artifacts"
export ROCM_PATH="$sdk" PATH="$sdk/lib/llvm/bin:$sdk/bin:/usr/bin:/bin"
export LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib"
export PYTHONDONTWRITEBYTECODE=1
git -C "$checkout" rev-parse HEAD >"$output/product-revision.txt"
git -C "$checkout" diff --exit-code HEAD -- projects/hipblaslt/device-library \
    projects/hipblaslt/tensilelite/cmake projects/hipblaslt/tensilelite/tensilelite/create_library \
    projects/hipblaslt/tensilelite-codegen projects/hipblaslt/tensilelite/tests/product-switch \
    >"$output/product-checkout.diff"

llvm="$sdk/lib/llvm/bin"
python="$stage/replay-venv/bin/python"
test -r /usr/include/c++/13/cmath
rocisa=$("$python" -I -c 'import rocisa._rocisa; print(rocisa._rocisa.__file__)')
sha256sum -c <<HASHES | tee "$output/staged-inputs.log"
74f473ce02b6089a7caf9c2da86ffe056431e28f16f98ce921a0551109dbbe1f  $rocisa
ef3c9a02cf63c27657c4c604b24267b850eed6361d2d519424a00cbb3ee04c4f  $llvm/amdclang++
14eacf28ab86bfb9c047770ddddc6f11539eb1466369beab10212c7997e74c98  $llvm/clang-offload-bundler
3a4db0f90a45844be78a068b47f886b7ba6000a75a88876d9999cb0bb46fb5f3  $llvm/ld.lld
HASHES

logic=gfx950_Cijk_Alik_Bjlk_HSS_BH_Bias_AH_SAV.yaml
logic_src="projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/GridBased/$logic"
mkdir "$TL22_LOGIC_DIR"
git -C "$checkout" show "HEAD:$logic_src" >"$TL22_LOGIC_DIR/$logic"
printf '227c5e1de449559157d23a57987307dd77f5711a3f21b6c16b3d48344896940e  %s\n' \
    "$TL22_LOGIC_DIR/$logic" | sha256sum -c

"$fixture/amdclang++" -std=c++20 -O2 \
    "$TL22_HIPBLASLT_SOURCE/tensilelite-codegen/compare-artifacts.cpp" \
    -o "$TL22_SWITCH_COMPARATOR"

"$fixture/product-build.sh" off2 DEFAULT ON &
off=$!
"$fixture/product-build.sh" on2 ON ON &
on=$!
failed=0
for child in "$off" "$on"; do
    wait "$child" || failed=1
done
test "$failed" -eq 0
for run in off2 on2; do
    [[ -f "$output/runs/$run/device-library/tensilelite-device-libraries.stamp" ]]
done

"$fixture/product-build.sh" on-repeat ON ON &
repeat=$!
"$fixture/product-build.sh" default-comments2 ON OFF &
bare=$!
pids=("$repeat" "$bare")
for mode in off on near-miss error; do
    "$fixture/observe-worker.sh" "$mode" &
    pids+=("$!")
done
failed=0
for child in "${pids[@]}"; do
    wait "$child" || failed=1
done
test "$failed" -eq 0

cmake=${TL_CMAKE:-/usr/bin/cmake}
ctest=$(dirname "$cmake")/ctest
mkdir "$output/reports"
for run in off2 on2; do
    case "$run" in
        off2) report=off ;;
        on2) report=on ;;
    esac
    "$ctest" --test-dir "$output/runs/$run" -R '^codegen-product-switch$' --no-tests=error \
        --output-on-failure --output-junit "$output/reports/$report.xml"
done

# Restore the incumbent in a new directory after verifying the native ON build.
"$fixture/product-build.sh" rollback2 OFF ON
test -f "$output/runs/rollback2/device-library/tensilelite-device-libraries.stamp"
"$ctest" --test-dir "$output/runs/rollback2" -R '^codegen-product-switch$' --no-tests=error \
    --output-on-failure --output-junit "$output/reports/rollback_off.xml"
"$ctest" --test-dir "$output/runs/rollback2" -R '^codegen-rollback$' --no-tests=error \
    --output-on-failure --output-junit "$output/reports/rollback.xml"
