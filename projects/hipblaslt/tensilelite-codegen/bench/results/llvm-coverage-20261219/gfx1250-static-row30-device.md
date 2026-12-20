# Compare gfx1250 Equality row 30 on a GPU

Row 30 now uses the same paired HIP loop as row 39. Its CPU replay and HIP runner share the exact input and output fixture. Grid 256 launches one main kernel per arm, two 64-row tiles for each of 128 batches. It passes the same 216-byte packet to both kernels and uses the compact batch pitches A8192, B1536 and C/D3072 in elements.

Both arms are checked against the CPU oracle before timing. Every timed launch must also verify all 393,216 FP16 D cells, unchanged A/B/C, the nonnull synchronizer marker and all allocation guards. The packet passes zero for workspace. GPU event intervals contain one GEMM launch per arm. The runner alternates the first arm and emits samples only after the requested pairs pass. Each `row30_sample` row lists the grid, round, position, arm and microseconds.

## Prepare and compare

Apply the after the earlier row 30 production and CPU replay patches. Apply the to rebuild the original with the same helper used for row 39.

Run this from the codegen directory. Set `build` to the selected device LTO build, `rocm_repo` to the ROCm Libraries repository containing the pinned revision, and `writer_python` to an interpreter with the pinned writer's dependencies and compatible rocisa extension. To use a prepared original image, set `ROW30_NATIVE_HSACO` to its path. The command verifies its hash and obtains its kernel symbol.

```bash
set -euo pipefail
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm_bin="$rocm/lib/llvm/bin"
gen="$build/generator-llvm-ordinary"
out=$(mktemp -d)
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64:$rocm/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
native_image=${ROW30_NATIVE_HSACO:-"$out/native.hsaco"}
if [[ ! -f "$native_image" ]]; then
  git -C "$rocm_repo" worktree add --detach "$out/writer" "$pin"
fi
native_symbol=$(python3 -B bench/prepare-gfx1250-row39-reference.py --row 30 \
  --rocm-root "$rocm" --writer-root "$out/writer" --writer-python "${writer_python:-python3}" \
  --output "$native_image")
printf '%s  %s\n' 11e99188345565f12dffd1f85515485e9981fe8693f4fd1867da80c50889c1cc \
  "$native_image" | sha256sum -c -

"${CXX:-clang++-20}" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" bench/k0-bench.cpp -L"$rocm/lib" -L"$rocm/lib64" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"
"$gen" --emit-config k0-128x24-wmma32-static-row30-grid256-compact --target gfx1250 --output "$out/llvm.s"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$out/llvm.s" -o "$out/llvm.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/llvm.o" -o "$out/llvm.hsaco"
llvm_symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$out/llvm.s")
pair=("$native_image" "$native_symbol" "$out/llvm.hsaco" "$llvm_symbol")
"$out/k0-bench" --gfx1250-row30 verify 256 "${pair[@]}" > "$out/verification.tsv"
"$out/k0-bench" --gfx1250-row30 time 256 "${pair[@]}" 10 30 > "$out/paired.tsv"
printf 'Results in %s\n' "$out"
```

Repeat with the other device LTO build. The native comparison uses the exact pinned row and symbols recorded in the.
