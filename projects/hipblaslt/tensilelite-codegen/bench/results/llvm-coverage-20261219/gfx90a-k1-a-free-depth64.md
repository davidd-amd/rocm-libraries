# gfx90a grouped DepthU64 with A contiguous along M

Four 110CU GridBased solutions combine the existing 32×32 grouped MFMA16
configuration at DepthU64 with either B layout and FP16 or FP32 output.
The LDS staging, grouped record loaders, reduction, and epilogue are the
same builders used for the other grouped configurations. The kernel still
uses 256 workitems, prefetch 2, and one split. Both device LTO modes passed
CPU replay against the pinned writer. Physical GPU timing is open.

| Catalog file under `aldebaran/110CU/GridBased` | Solution index | Named request | `--operand-layout` |
| --- | ---: | --- | --- |
| `aldebaran_Cijk_Ailk_Bjlk_HSS_BH_Bias_GG_HAH_SAV.yaml` | 90 | `k1-32x32-mfma16` | `a-free` |
| `aldebaran_Cijk_Ailk_Bjlk_HHS_BH_Bias_GG_HAH_SAV.yaml` | 90 | `k1-32x32-mfma16-hhs` | `a-free` |
| `aldebaran_Cijk_Ailk_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` | 86 | `k1-32x32-mfma16` | `a-free-b-k` |
| `aldebaran_Cijk_Ailk_Bljk_HHS_BH_Bias_GG_HAH_SAV.yaml` | 86 | `k1-32x32-mfma16-hhs` | `a-free-b-k` |

Inspection admits 12 of the 2,200 rows across the 16 pinned gfx90a grouped
catalogs in both device LTO modes. The four rows above are the only additions.
Each YAML selection matches its named request and a repeated generation
byte for byte at the assembly, relocatable object, and linked image stages.
All 29 fields in their 144-byte v3 launch
packets match the original writer. D and C are addresses at offsets 72 and
80. In HHS the addresses point to FP16 data. In HSS they point to FP32 data.
The LLVM images reserve 25,856 bytes of LDS per workgroup.

Each LLVM image and its writer reference match 55,928 D values and 116,374
padding slots across 12 packed and external dispatches. A shifted A pointer
and a missing bias each fail in the targeted record on both routes. The
writer fixture uploads a 32-byte prefix before each operand to cover its
edge loads. The LLVM replay uses standard allocations with buffer checks.
The eight previously selected gfx90a grouped rows and six named K0 or K1
requests retain their exact assembly in each LTO build. The generator also
rejects six incompatible named requests in each build.

## Reproduce

Use the catalog at ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.
Catalog paths are relative to
`projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Rebuild the writer from `72b46468583fbf282b8b207e756133547aefc3ad` with the
native rocisa extension from `507324fffa540b53e9e2d4da45ddce57742c5417`.
Keep the selected solution, problem type, and YAML defaults. Emit the
original with `codegen_harness.emit_kernels_from_logic(..., canonical=False, limit=1)`.
The proof uses host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM 22.0.0git at
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Repeat with `TL_ENABLE_LLVM_LTO=OFF` and `ON`. Choose `request`, `layout`,
`index`, and `catalog` from the table. Use `cd=f16` for HHS and `cd=f32`
for HSS. Set `out` to a new output directory.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
  --output "$out/catalog.s" --launch-abi standalone-v3 --solution-index "$index"
for variant in first repeat; do
  "$build/generator-llvm-ordinary" --emit-config "$request" --target gfx90a \
    --output "$out/$variant.s" --operand-layout "$layout" --depth-u 64
done
for variant in catalog first repeat; do
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj \
    "$out/$variant.s" -o "$out/$variant.o"
  "$llvm_bin/ld.lld" -shared --no-undefined "$out/$variant.o" -o "$out/$variant.hsaco"
done
for suffix in s o hsaco; do
  cmp "$out/catalog.$suffix" "$out/first.$suffix"
  cmp "$out/first.$suffix" "$out/repeat.$suffix"
done
"$llvm_bin/llvm-readobj" --notes "$out/first.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$out/first.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" "$out/first.hsaco" \
  "$symbol" --k1-operand-layout gfx90a "$layout" 32x32 f16 "$cd"
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx90a-catalog$'
```

[Catalog, original writer, and LLVM hashes](gfx90a-k1-a-free-depth64.tsv)

## Verify on a gfx90a device

The HIP runner tests the four pinned HSS and HHS row and layout
combinations through the packed and external grouped launch interfaces.
Each image receives the same logical inputs, leading dimensions and batch
strides. HHS uses actual FP16 C and D storage. HSS uses FP32 C and D.
The original writer's A and B buffers include 32 readable bytes before
each matrix pointer for its edge loads. LLVM gets the usual allocations
with the fixture's requested operand alignment.

The two fixture sets are nine strided and batched records and 129 sparse
records. They use mixed ReLU, clamp and identity activations,
scale-alpha vectors, FP32 and FP16 bias, beta-active records and null A/B
when alpha is zero. Each image must match the CPU bit for bit across
47,214 logical D values and 42,346 D padding slots in the four launches.
The runner also checks 16-byte D guards and confirms that the argument
record buffers retain their contents.

Set `FREE64_ORIGINALS` to the directory containing the four writer
captures. Each capture should be stored at
`$FREE64_ORIGINALS/<catalog-stem>-<index>/original.hsaco`. The writer
source and recipe above reproduce these artifacts. The commands verify
the catalog, original and candidate hashes against the recorded manifest.

```bash
set -euo pipefail
: "${FREE64_ORIGINALS:?Set FREE64_ORIGINALS to the pinned writer captures}"
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx90a-free64.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
manifest="$component/bench/results/llvm-coverage-20261219/gfx90a-k1-a-free-depth64.tsv"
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

while IFS=$'\t' read -r rel catalog_sha writer_sha lto stem row layout cd asm_sha obj_sha image_sha rest; do
  folder="$out/$lto/$stem"
  mkdir -p "$folder"
  catalog="$folder/catalog.yaml"
  original="$FREE64_ORIGINALS/$stem-$row/original.hsaco"
  git -C "$repo" show "$pin:$logic/$rel" > "$catalog"
  printf '%s  %s\n' "$catalog_sha" "$catalog" "$writer_sha" "$original" | sha256sum --check
  for run in first repeat; do
    base="$folder/$run"
    "$out/build-$lto/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
      --output "$base.s" --launch-abi standalone-v3 --solution-index "$row"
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
  "$out/k1-bench" --gfx90a-free64 verify "$row" "$cd" "$original" "$original_symbol" \
    "$candidate" "$llvm_symbol" | tee "$folder/verify.tsv"
  test "$(grep -c '^free64_verified' "$folder/verify.tsv")" -eq 8
done < <(tail -n +2 "$manifest")
```

The scoped correctness mode builds with Clang 20 and ROCm 7.2.4.
Bounds-checked CPU replay passed the exact fixture sets for the four
writer images and all eight LLVM images. Its shifted-A and missing-bias
controls fail only in the affected record on both routes. Removing the
prefix fails for all four originals on the FP16 load two bytes before A.
Repeat with
`--gfx90a-free64 ROW f16|f32 original|llvm` on the rocJitsu runner to select
the matching allocation policy. Physical GPU verification is pending.
