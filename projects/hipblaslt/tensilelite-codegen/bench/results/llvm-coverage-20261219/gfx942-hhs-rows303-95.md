# gfx942 HHS split-K rows 303 and 95

**Both 128×128 profiles reuse the current MFMA16, DepthU64/PGR2, traversal
and FP32 workspace emitters.** A typed four-plane selection lets those
emitters consume the ordinary GSU4 launch. The existing host-side
conversion contract now derives the `PostGSU4` helper from the split count.
CPU replay matches the native outputs. LLVM's linked images use
65,536 bytes of LDS compared with 34,816 bytes in the pinned originals.
Hardware correctness and performance for this pair are pending.

| Source row | GEMM packet | Converter packet | Complete correctness cases per image |
| --- | --- | --- | ---: |
| 303 | v3, 33 fields, 176 bytes | 128 explicit bytes, 384 total | 12 |
| 95 | v3, 26 fields, 136 bytes | 96 explicit bytes, 352 total | 6 |

Both catalog entries have FP16 A/B/C/D with A and B contiguous along K.
Their exact ordinary non-coalesced MultipleBuffer schedule uses four
planes, round-robin workgroups, WGM8/XCC1 and Y stagger64/stride512/shift2.
The replay packs `0x22404004` and `0x4c010008` for the pinned 304-CU
MI300X case. The unchanged workspace builder adds
`split_index * (M * N * batches)` under the host's packed strides.
The gemm launch routes both C and D to the FP32 workspace. The converter
receives final C/D strides and a separate workspace address. The code
reuses scalar stores independent of the source writer's vector width of
four. Conversion retains the host's vector-width choice for the final D.

Rows 303 and 95 explicitly require `--narrow-split-workspace 4` and
`--launch-abi standalone-v3-176` or `standalone-v3-136`. The selector
checks each UID, exact geometry, original mapping and stagger settings,
strided HHS data and epilogue declarations, and source vector widths.
The runtime guard requires ordinary non-coalesced round-robin GSU4. A
two-split launch, a launch with round-robin cleared and a coalesced
launch issue no memory operations. Two-plane output for rows 327 and
119 keeps all four recorded assembly hashes across the two LTO modes.
The HHS four-plane check admits rows 303 and 95 across the 72 pinned
Equality catalogs and 3,929 rows in each mode. The same selector also
admits the [verified BBS row 32](gfx942-bbs-row32.md).

## What the checks cover

| Replay result per image | Row 303 | Row 95 |
| --- | ---: | ---: |
| FP32 workspace values compared | 1,789,508 | 1,123,860 |
| Valid FP16 D elements compared | 447,377 | 280,965 |
| FP16 D padding slots checked | 24,753 | 15,497 |

The complete fixtures cover batch edges, tails, an empty split, WGM
remainder tiles and converter widths 1, 2 and 4. Row 303 also covers
FP16 and FP32 bias, row scale and ReLU. On a two-workgroup prefix of the
ordinary grid, each native and LLVM GEMM writes only the first workspace
plane. Deliberately moving the GEMM or converter workspace pointer
by four bytes causes its respective oracle to fail. The part checks use
an independent CPU reference. Bounds checking stays enabled throughout.

Both linked LLVM builds have the same notes as the pinned writers for
every ordered GEMM argument, wave64, workgroups of 256 and the 11-word
preload. The writer's descriptor size word is zero and the LLVM
descriptor contains the full size, as for the earlier two-plane rows.
The `llvm-k0-gfx90a-kernel` CDNA integration test and
`gsu-workspace-test` both pass in both modes. Both LLVM builds use no private scratch. Their VGPR metadata counts
are 489 with device LTO off and 388 with LTO on. The linked native
objects report 103 VGPRs before considering the separate accumulator
register allocation. Two candidate invocations per mode match
assembly, relocatable ELF and linked ELF byte for byte.

## Sources and replay commands

Use the gfx942 Aquavanjaram Equality catalogs pinned at
`e5f73a02845b4d3458fb4cf7c590de2e0357948c` under
`projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Row 303 with UID `0uR2vpka1qgE` uses
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml`
with SHA-256 `292c6449ee71d123100da75c4bf6523a47f1d1fa39c1c758e3e43036a296ac96`.
Row 95 with UID `0uR2vpl0tAqV` uses
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_UserArgs.yaml`
with SHA-256 `bda7bba76b55415ccd84aa59d13b5bdd6b0d83c75ed2b43850d69e87f106fe9a`.

Use [row 327's pinned writer and toolchain recipe](gfx942-k0-split-row327.md#repeat-the-comparison).
Keep only the exact solution and its original declarations for native
GEMM capture. Set the isolated converter generation cap to
`GlobalSplitUPGR=4`. The pinned host selects cap four from the active
four splits. The six full converter symbols and three compact symbols
retain the argument layout of their `PostGSU2` counterparts.
The linked SHA-256 values follow.

| Artifact | Row 303 | Row 95 |
| --- | --- | --- |
| Pinned GEMM | `329a660967b60807e1ac90141eb4b78ba5135def58418b4260eb75f098f4699f` | `5a3d91b08f0eb5778c8bf8509da4543708f172dc61704308393a7a1798dee1d9` |
| Pinned converter | `a632442504450c40086527ab765835bc895a7b67477082561ad0635abde66adb` | `52a76dde1d0caa7198cf99a81cfdb088f9e9c370342d321818e30e8d2e87618e` |
| LLVM device LTO off | `e3834b601199246167b09ad0eece0a3ed4a55f2eb716ba0f6e311023cd90996a` | `312ba099a420285f9be72395ffac2367d3bd489a49a6aa76270c93074e334099` |
| LLVM device LTO on | `6432d6499c252f858cb99d18b9229854ed0c71f8ed5cc609816b0abf5e770ae3` | `7791f5a4f320653fc1c24f4040ec14cd93faf664ee0ad5c990c706ebcc51daee` |

Set `row=303` and `abi=176` for the full row, or `row=95` and
`abi=136` for the compact row. Use the matching catalog and converter.
Repeat with a separate build directory for each device LTO mode.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --output "$out/kernel.s" \
  --solution-index "$row" --narrow-split-workspace 4 --launch-abi "standalone-v3-$abi"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
for image in "$original" "$out/kernel.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2; exit}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    "--gfx942-narrow-split-row$row" "$converter"
done
ctest --test-dir "$build" -R '^(llvm-k0-gfx90a-kernel|gsu-workspace-test)$' \
  --no-tests=error --output-on-failure
```

## Verify on gfx942 hardware

The same HIP runner used for row 119 now compares four-plane rows 95,
303 and [BF16 row 32](gfx942-bbs-row32.md). The row selects its physical
storage, workgroup order and launch format. Each original/LLVM pair
receives the same packet for the GEMM and the same pinned converter.
The runner checks that GEMM writes the four FP32 partial planes and
leaves D alone. Conversion must then produce the reference FP16 or
BF16 D bits and preserve all the partials. Both launches preserve the
16-byte outer guards and D padding.

Each image runs six alpha/beta-only cases, including converter widths
1, 2 and 4, odd batched tiles, short K with empty splits, stagger and WGM
remainder. Row 303 runs six additional conversions with row scale,
ReLU and FP16 or FP32 bias to exercise each width. The CPU replay also
checks the partial-grid workgroup order and deliberately shifted pointers.

Use the ROCm 7.2.4 SDK and Clang 20. Run the block from your checkout
with `FOUR_SPLIT_ROW` set to 95, 303 or 32. Set
`FOUR_SPLIT_ORIGINAL` and `FOUR_SPLIT_CONVERTER` to that row's linked
writer artifacts. Each invocation compares the original against both
LLVM device LTO builds.

```bash
set -euo pipefail
row=${FOUR_SPLIT_ROW:?Set the catalog row to 95, 303 or 32}
original=${FOUR_SPLIT_ORIGINAL:?Set the row's linked original GEMM}
converter=${FOUR_SPLIT_CONVERTER:?Set the row's linked original converter}
case "$row" in
  95)
    catalog_name=Alik_Bljk_HHS_BH_UserArgs
    original_sha=5a3d91b08f0eb5778c8bf8509da4543708f172dc61704308393a7a1798dee1d9
    converter_sha=52a76dde1d0caa7198cf99a81cfdb088f9e9c370342d321818e30e8d2e87618e
    catalog_sha=bda7bba76b55415ccd84aa59d13b5bdd6b0d83c75ed2b43850d69e87f106fe9a
    abi=136
    records=12
    ;;
  303)
    catalog_name=Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs
    original_sha=329a660967b60807e1ac90141eb4b78ba5135def58418b4260eb75f098f4699f
    converter_sha=a632442504450c40086527ab765835bc895a7b67477082561ad0635abde66adb
    catalog_sha=292c6449ee71d123100da75c4bf6523a47f1d1fa39c1c758e3e43036a296ac96
    abi=176
    records=24
    ;;
  32)
    catalog_name=Ailk_Bljk_BBS_BH_UserArgs
    original_sha=e931a0eb9cfde5f8aaeb85c2fde0d4c44d2ea2735179763f737b4130ad22225e
    converter_sha=a3363069de206a717f1229b6e46ba7c926fcff3a9c6804ec4199d17c5745f5f0
    catalog_sha=0812da4d9ac3372afcebbdc0359c7891f4d43d4f6466f98798593b42bf6b325d
    abi=136
    records=12
    ;;
  *) exit 2 ;;
esac
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d "/tmp/gfx942-four-split-$row.XXXXXX")
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/Equality
catalog="$out/catalog.yaml"
git -C "$repo" show "$pin:$logic/aquavanjaram_Cijk_$catalog_name.yaml" > "$catalog"
printf '%s  %s\n' "$catalog_sha" "$catalog" "$original_sha" "$original" \
  "$converter_sha" "$converter" | sha256sum --check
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
  -isystem "$runtime/include" "$component/bench/k0-bench.cpp" "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"

original_symbol=$("$llvm/llvm-readobj" --notes "$original" | awk '/^    \.name:/ && !n++ {print $2}')
test -n "$original_symbol"
for lto in OFF ON; do
  build="$out/build-$lto"
  folder="$out/$lto"
  mkdir -p "$folder"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for run in first repeat; do
    base="$folder/$run"
    "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --output "$base.s" \
      --solution-index "$row" --narrow-split-workspace 4 --launch-abi "standalone-v3-$abi"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  for ext in s o hsaco; do cmp "$folder/first.$ext" "$folder/repeat.$ext"; done
  candidate="$folder/first.hsaco"
  llvm_symbol=$("$llvm/llvm-readobj" --notes "$candidate" | awk '/^    \.name:/ && !n++ {print $2}')
  test -n "$llvm_symbol"
  "$out/k0-bench" --gfx942-four-split verify "$row" "$original" "$original_symbol" \
    "$candidate" "$llvm_symbol" "$converter" | tee "$folder/verify.tsv"
  test "$(grep -c '^four_split_verified' "$folder/verify.tsv")" -eq "$records"
done
```

The host runner compiles and links with Clang 20 and ROCm 7.2.4. The
exact fixtures passed bounds-checked CPU replay with the three originals
and both LLVM LTO builds, including the 16-byte D guards and narrow
output bits. Physical GPU verification is pending.
