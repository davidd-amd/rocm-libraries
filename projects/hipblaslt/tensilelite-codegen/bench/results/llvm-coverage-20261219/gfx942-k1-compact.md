# gfx942 grouped alpha/beta-only launch packet

The two gfx942 FreeSize row-4 solutions reuse the 32×32 grouped MFMA16
builder and the existing compact packet. They use A contiguous along M,
B contiguous along K, 256 workitems, DepthU32, prefetch 2, one split,
and scalar output stores. Their source schedule uses WGM=1, XCC=1,
no stagger, and `SourceSwap: false`.

| Catalog under `aquavanjaram/gfx942/FreeSize` | Named request | C/D storage |
| --- | --- | --- |
| `aquavanjaram_Cijk_Ailk_Bljk_HSS_BH_GG_UserArgs.yaml` | `k1-32x32-mfma16-compact` | FP32 |
| `aquavanjaram_Cijk_Ailk_Bljk_HHS_BH_GG_UserArgs.yaml` | `k1-32x32-mfma16-hhs-compact` | FP16 |

The pinned writer and LLVM images agree on all 22 version-3 launch
fields in the 104-byte segment. The writer's address calculations
confirm an 88-byte packed record after the workgroup table and a
196-byte external record. The existing routing, record loaders,
reduction, and alpha/beta output serve both gfx90a and gfx942.

The four generated images match their original writers on the packed
and external routes in both device LTO modes. Ten CPU cases compare
61,802 output values and 85,488 padding slots per image. They exercise
batched tails, beta, zero alpha, 129 records, WGM=1 prefix selection,
and allocation guards. A shifted A pointer fails the affected
record on each route, and a 124-byte packed stride fails the check. The
writer's vector load crosses the lower edge of the A allocation in the
third packed case. The reference fixture uploads each operand inside
one allocation with 32 bytes of slack on both ends. LLVM passes with
standard allocations. Physical GPU timing is open.

Only index 4 in each of the two 460-row compact source files passes the
selector. Named, catalog, and repeated output match bit for bit through
linking. All 60 comparisons of prior admitted assembly bytes passed
across both LTO modes, covering 24 gfx90a rows and six gfx942 rows in each.

## Reproduce

Use the [same pinned catalog and writer revisions](gfx90a-k1-compact.md).
Catalog paths are relative to `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Select row 4, preserve the YAML defaults and problem type, and run the
writer on gfx942. Repeat with `TL_ENABLE_LLVM_LTO=OFF` and `ON`.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
  --output "$out/catalog.s" --launch-abi standalone-v3-104 --solution-index 4
"$build/generator-llvm-ordinary" --emit-config "$request" --target gfx942 \
  --output "$out/named.s"
cmp "$out/catalog.s" "$out/named.s"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj \
  "$out/catalog.s" -o "$out/catalog.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/catalog.o" -o "$out/catalog.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$out/catalog.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$out/catalog.hsaco" \
  "$symbol" --gfx942-k1-compact "$cd"
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx942-catalog$'
```

Set `cd=f32` for HSS or `cd=f16` for HHS.
[Catalog, original writer, and LLVM artifact hashes](gfx942-k1-compact.tsv)

## Verify row 4 on a gfx942 device

The HIP runner uses the compact 104-byte launch packet and the same
88-byte packed and 196-byte external records as the gfx90a device check.
Row 4 sets WGM1 and XCC1. The group field uses the device's compute-unit
count, which packs `0x4c010001` on a 304-CU MI300X. The writer's A and B
each have 32 bytes of contiguous slack at both ends. LLVM uses the usual
operand allocations. The C/D type and operand pitches match within each
original/LLVM comparison.

The eight complete launches per image cover standard, aligned, skewed
and 129-record groups through both routes. They compare 51,564 D values
and 44,516 padding slots bit for bit, check the 16-byte D guards and
confirm that the record buffer retains its contents.

Set `GFX942_ROW4_ORIGINALS` to the directory containing the pinned
writer captures as `<catalog-stem>/original.hsaco`. Run these commands
from your repository checkout with the ROCm 7.2.4 SDK and Clang 20.

```bash
set -euo pipefail
: "${GFX942_ROW4_ORIGINALS:?Set GFX942_ROW4_ORIGINALS to the row-4 writer captures}"
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx942-k1-row4.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
manifest="$component/bench/results/llvm-coverage-20261219/gfx942-k1-compact.tsv"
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

while IFS=$'\t' read -r lto rel row layout cd padded catalog_sha writer_sha asm_sha obj_sha image_sha rest; do
  stem=${rel##*/}
  stem=${stem%.yaml}
  folder="$out/$lto/$stem"
  mkdir -p "$folder"
  catalog="$folder/catalog.yaml"
  original="$GFX942_ROW4_ORIGINALS/$stem/original.hsaco"
  git -C "$repo" show "$pin:$logic/$rel" > "$catalog"
  printf '%s  %s\n' "$catalog_sha" "$catalog" "$writer_sha" "$original" | sha256sum --check
  for run in first repeat; do
    base="$folder/$run"
    "$out/build-$lto/generator-llvm-ordinary" --emit-k1-yaml "$catalog" \
      --output "$base.s" --launch-abi standalone-v3-104 --solution-index "$row"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  for ext in s o hsaco; do cmp "$folder/first.$ext" "$folder/repeat.$ext"; done
  candidate="$folder/first.hsaco"
  printf '%s  %s\n' "$asm_sha" "$folder/first.s" "$obj_sha" "$folder/first.o" \
    "$image_sha" "$candidate" | sha256sum --check
  original_symbol=$("$llvm/llvm-readobj" --notes "$original" | awk '/^    \.name:/ && !n++ {print $2}')
  llvm_symbol=$("$llvm/llvm-readobj" --notes "$candidate" | awk '/^    \.name:/ && !n++ {print $2}')
  test -n "$original_symbol" && test -n "$llvm_symbol"
  "$out/k1-bench" --gfx942-compact verify "$row" "$cd" "$original" "$original_symbol" \
    "$candidate" "$llvm_symbol" | tee "$folder/verify.tsv"
  test "$(grep -c '^compact_verified' "$folder/verify.tsv")" -eq 16
done < <(tail -n +2 "$manifest")
```

Clang 20 and ROCm 7.2.4 compile and link the HIP runner. The
`--gfx942-compact-device 4 f16|f32 original|llvm` CPU replay passes the
same eight complete launches with bounds checking. Hardware verification
is pending.
