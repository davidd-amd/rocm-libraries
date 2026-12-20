# gfx1250 row 641 paired GPU comparison

The existing paired HIP runner can launch row 641 grid 95 through one additional typed profile. Its existing fields carry the problem extent, K-tail length, 95 workgroups, 19 runtime planes, native converter symbol and five converter workgroups. The fixture now marks each of the three live K values in the last block. The optional profile patch reuses the paired runner, the launch-packet builder, the same four pitch cases and the same HIP event handling.

Use the pinned original row 641 main and the original `PostGSU16_VW4` converter from the [row 246 native comparison](gfx1250-static-row246-parallel.md). Set `writer_root` to the pinned ROCm Libraries checkout and `native_converter` to that verified converter image. The command below rebuilds the main from the pinned Equality catalog or verifies an existing copy at `native_main`. The writer needs the Python environment with TensileLite dependencies and rocisa. Repeat the recipe with each device LTO build. The benchmark checks native and LLVM for all four A/B pitch pairs before timing and verifies them again afterwards. Each event interval covers the two kernels together.

```bash
set -euo pipefail
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm_bin="$rocm/lib/llvm/bin"
gen="$build/generator-llvm-ordinary"
out=$(mktemp -d)
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

native_main=${native_main:-"$out/gfx1250-row641-original.hsaco"}
native_symbol=$(python3 bench/prepare-gfx1250-row39-reference.py --row 641 \
  --writer-root "$writer_root" --rocm-root "$rocm" --output "$native_main")
printf '%s  %s\n' \
  b8ed35d7636c63dfd1edbf7c4ca310d42266b218d437f1c7d13e18e8f96ad5b8 "$native_main" \
  07661366263396fc9c688df4d4e9d14d447ad0098b41809eceedae9ea65e5b77 "$native_converter" \
  | sha256sum -c -
test -n "$native_symbol"

"${CXX:-clang++-20}" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" bench/k0-bench.cpp -L"$rocm/lib" -L"$rocm/lib64" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"
profile=k0-32x146-wmma32-static-row641-grid95-kk
"$gen" --emit-config "$profile" --target gfx1250 --output "$out/main.s"
"$gen" --emit-converter "$profile" --target gfx1250 --output "$out/converter.s"
for stage in main converter; do
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
    "$out/$stage.s" -o "$out/$stage.o"
  "$llvm_bin/ld.lld" -shared --no-undefined "$out/$stage.o" -o "$out/$stage.hsaco"
done
pair=("$native_main" "$native_symbol" "$native_converter" "$out/main.hsaco" "$out/converter.hsaco")
"$out/k0-bench" --gfx1250-row641-parallel19 verify "${pair[@]}" > "$out/verification.tsv"
"$out/k0-bench" --gfx1250-row641-parallel19 time "${pair[@]}" 10 30 > "$out/paired.tsv"
printf 'Results in %s\n' "$out"
```

The grid 5 direct kernel already has CPU correctness coverage through CTest. Its one-kernel timing requires a separate typed direct comparison profile. Physical gfx1250 timing remains unmeasured.
