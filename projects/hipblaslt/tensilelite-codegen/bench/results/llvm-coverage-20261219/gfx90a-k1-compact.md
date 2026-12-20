# gfx90a grouped alpha/beta-only launch packet

Two 110CU GridBased row-2 solutions now select through the shared gfx90a
K1 builders. Both operands are contiguous along K. Both use a 32×32
MFMA16 tile, 256 workitems, DepthU32, prefetch 2 and one split. HSS stores
FP32 C/D and HHS stores FP16 C/D. The launch contract contains alpha and
beta and omits the bias, scale, and activation fields.

| Catalog under `aldebaran/110CU/GridBased` | Named request |
| --- | --- |
| `aldebaran_Cijk_Alik_Bljk_HSS_BH_GG.yaml` | `k1-32x32-mfma16-compact` |
| `aldebaran_Cijk_Alik_Bljk_HHS_BH_GG.yaml` | `k1-32x32-mfma16-hhs-compact` |

All 22 original version-3 argument fields match the 104-byte LLVM
launch packet, including the C and D types. Packed groups have an
88-byte stride after four bytes per record for the workgroup table.
External groups keep the `DeviceUserArguments` stride of 196 bytes.
The existing optional argument pointers in external records can point
to unmapped memory because the alpha/beta-only kernel does not use them.
The original and LLVM images retain their own dispatch descriptors.

Both writer images and all four generated images pass ten packed and
external CPU dispatches per image. These compare 60,010 D values and
87,280 padding slots with an independent GEMM calculation. The fixtures
include a seven-workgroup WGM8 prefix, up to 129 records, nonzero beta,
zero alpha, batched tails, and argument buffer guards. A shifted A
pointer fails only the second record on both routes. Substituting
124-byte packed records also fails. All four linked code objects match
their named and repeated builds byte for byte. The inspector admits
14 of 2,200 pinned rows in both LTO builds, exactly two more than before.
All 24 previously admitted full-epilogue assembly comparisons match.
Physical GPU timing remains open.

## Reproduce

Use the YAML from ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`
under `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Rebuild the original with the writer from
`72b46468583fbf282b8b207e756133547aefc3ad`, native rocisa from
`507324fffa540b53e9e2d4da45ddce57742c5417`, and the selected YAML defaults
and problem type. Use `codegen_harness.emit_kernels_from_logic(..., canonical=False, limit=1)`.
Build the LLVM generator with `TL_ENABLE_LLVM_ORDINARY=ON` and
`TL_ENABLE_LLVM_LDS_PILOT=ON`, once per device LTO setting. The proof used
host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM revision
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
  --output "$out/catalog.s" --launch-abi standalone-v3-104 --solution-index 2
"$build/generator-llvm-ordinary" --emit-config "$request" --target gfx90a \
  --output "$out/named.s"
cmp "$out/catalog.s" "$out/named.s"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj \
  "$out/catalog.s" -o "$out/catalog.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/catalog.o" -o "$out/catalog.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$out/catalog.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" "$out/catalog.hsaco" \
  "$symbol" --gfx90a-k1-compact "$cd"
```

Set `cd=f16` for HHS or `cd=f32` for HSS. Repeat the replay with the
original linked image and its symbol. Use `ctest --test-dir "$build"
-R '^llvm-k1-gfx90a-catalog$' --output-on-failure` to check catalog
selection, the descriptor and rejected launch ABI options. Pass a
rocJitsu runner built with `--gfx90a-k1-compact` to enable linked replay
from that test. [Catalog, writer, and generated artifact hashes](gfx90a-k1-compact.tsv)

## Verify on a gfx90a device

The HIP runner compares the two K/K DepthU32 row-2 kernels with their
pinned originals. Each arm runs standard, aligned, skewed and sparse
129-record groups through both packed and external launches. Each image
must match 51,564 D values and 44,516 padding slots bit for bit, preserve
the 16-byte D guards, and leave the record buffer intact. The original
and LLVM use the same pitches and allocation policy. HHS stores C and D
in FP16 and HSS stores them in FP32.

The HIP launch submits 104 bytes. It packs each device record using the
88-byte packed layout or the 196-byte external layout. The optional
external fields are zero in this device check. The separate CPU replay
controls still use unmapped optional pointers, deliberately shift A,
and try the 124-byte stride to test the compact ABI boundary.

Set `COMPACT_ORIGINALS` to the directory containing the HSS and HHS
writer captures. The path for each image is
`$COMPACT_ORIGINALS/<catalog-stem>/original.hsaco`. Run the block from the
repository root with the pinned ROCm 7.2.4 SDK and Clang 20.

```bash
set -euo pipefail
: "${COMPACT_ORIGINALS:?Set COMPACT_ORIGINALS to the row-2 writer captures}"
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx90a-k1-compact.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
catalogs=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aldebaran/110CU/GridBased
manifest="$component/bench/results/llvm-coverage-20261219/gfx90a-k1-compact.tsv"
"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm/amdclang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
git -C "$repo" rev-parse HEAD > "$out/revision.txt"

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k1-bench.cpp" "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k1-bench"

for lto in off on; do
  cmake -S "$component" -B "$out/build-$lto" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="${lto^^}"
  cmake --build "$out/build-$lto" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
done

while IFS=$'\t' read -r lto precision cd catalog_sha writer_sha asm_sha obj_sha image_sha rest; do
  stem="aldebaran_Cijk_Alik_Bljk_${precision}_BH_GG"
  folder="$out/$lto/$precision"
  mkdir -p "$folder"
  catalog="$folder/catalog.yaml"
  original="$COMPACT_ORIGINALS/$stem/original.hsaco"
  git -C "$repo" show "$pin:$catalogs/$stem.yaml" > "$catalog"
  printf '%s  %s\n' "$catalog_sha" "$catalog" "$writer_sha" "$original" | sha256sum --check
  for run in first repeat; do
    base="$folder/$run"
    "$out/build-$lto/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
      --output "$base.s" --launch-abi standalone-v3-104 --solution-index 2
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  for ext in s o hsaco; do cmp "$folder/first.$ext" "$folder/repeat.$ext"; done
  candidate="$folder/first.hsaco"
  printf '%s  %s\n' "$asm_sha" "$folder/first.s" "$obj_sha" "$folder/first.o" \
    "$image_sha" "$candidate" | sha256sum --check
  original_symbol=$("$llvm/llvm-readobj" --notes "$original" | awk '/^    \.name:/ && !n++ {print $2}')
  llvm_symbol=$("$llvm/llvm-readobj" --notes "$candidate" | awk '/^    \.name:/ && !n++ {print $2}')
  test -n "$original_symbol" && test -n "$llvm_symbol"
  "$out/k1-bench" --gfx90a-compact verify "$cd" "$original" "$original_symbol" \
    "$candidate" "$llvm_symbol" | tee "$folder/verify.tsv"
  test "$(grep -c '^compact_verified' "$folder/verify.tsv")" -eq 16
done < <(tail -n +2 "$manifest")
```

Clang 20 and ROCm 7.2.4 compile and link the HIP runner. Both pinned
originals and both LLVM LTO builds per precision pass the exact eight
device fixtures in bounds-checked CPU replay. The replay command is
`--gfx90a-compact-device f16|f32`. Hardware verification is pending.
