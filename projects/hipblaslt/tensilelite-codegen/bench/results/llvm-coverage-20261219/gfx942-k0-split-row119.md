# gfx942 HHS row 119 with an alpha/beta-only epilogue

Row 119 reuses row 327's 96×128 MFMA16 tile, DepthU64 loop and two
FP32 workspace planes. Its GEMM takes a 136-byte launch packet with 26
arguments. The original and LLVM metadata agree field for field. The
host-selected converter uses a 96-byte explicit argument packet in a
352-byte segment.

The original and both device LTO builds passed five bounds-checked
workloads through GEMM and conversion. Each image matched 223,368 FP32
workspace values, 111,684 FP16 output values and 8,298 padding slots.
Both deliberately shifted workspace addresses were detected. The replay
exercises the host's converter widths of 1, 2 and 4, and checks that GEMM
preserves D while conversion preserves the partials. The full-format
row 327 keeps its recorded assembly in both LTO builds. In the pinned
3,929-row gfx942 Equality sample, the narrow split selector now accepts
rows 119 and 327. Hardware correctness and timing are pending.

## Repeat

Use the `aquavanjaram_Cijk_Alik_Bljk_HHS_BH_UserArgs.yaml` Equality catalog
at ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Follow the
[row 327 toolchain and writer build](gfx942-k0-split-row327.md#repeat-the-comparison)
for solution 119. Its pinned converter symbols are
`Cijk_SH_PostGSU2_VW1`, `Cijk_SH_PostGSU2_VW2` and `Cijk_SH_PostGSU2_VW4`.
Use the same linked converter for the writer image and both LLVM builds.

```sh
for run in first repeat; do
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$out/$run.s" --solution-index 119 --narrow-split-workspace 2 \
    --launch-abi standalone-v3-136
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 \
    -filetype=obj "$out/$run.s" -o "$out/$run.o"
  "$llvm_bin/ld.lld" -shared --no-undefined "$out/$run.o" -o "$out/$run.hsaco"
done
for ext in s o hsaco; do cmp "$out/first.$ext" "$out/repeat.$ext"; done
for image in "$original" "$out/first.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2; exit}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    --gfx942-narrow-split-row119 "$converter"
done
```

[Artifact hashes](gfx942-k0-split-row119.tsv) · [Converter fields](gfx942-row119-converter-abi.tsv)

## Verify on a gfx942 device

The HIP runner launches the pinned original GEMM and one LLVM GEMM on
identical inputs. It checks both FP32 workspace planes before running the
original converter, and confirms that GEMM leaves final D untouched.
Conversion must then match the full FP16 D buffer, including its padding,
and preserve both workspace planes. The runner checks 16-byte guards
around the workspace and D after each launch. The five fixtures above
exercise VW1, VW2 and VW4, an empty split and multiblock stagger.

HIP receives only the 96 explicit conversion bytes. The runtime supplies
the hidden fields in the 352-byte segment. [ROCm 7.2.4 module launch](https://github.com/ROCm/rocm-systems/blob/rocm-7.2.4/projects/clr/hipamd/src/hip_module.cpp#L350) · [ROCm 7.2.4 hidden arguments](https://github.com/ROCm/rocm-systems/blob/rocm-7.2.4/projects/clr/rocclr/device/rocm/rocvirtual.cpp#L3472)

Run the following from the repository root on the gfx942 host. Set
`ROW119_ORIGINAL` and `ROW119_CONVERTER` to the verified code objects
described above. These commands run correctness checks only.

```bash
set -euo pipefail
: "${ROW119_ORIGINAL:?Set ROW119_ORIGINAL to the pinned row 119 GEMM}"
: "${ROW119_CONVERTER:?Set ROW119_CONVERTER to the pinned PostGSU2 helper}"
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx942-row119.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
catalog_path="$logic/aquavanjaram/gfx942/Equality/aquavanjaram_Cijk_Alik_Bljk_HHS_BH_UserArgs.yaml"
catalog="$out/catalog.yaml"
git -C "$repo" show "$pin:$catalog_path" > "$catalog"
printf '%s  %s\n' \
  bda7bba76b55415ccd84aa59d13b5bdd6b0d83c75ed2b43850d69e87f106fe9a "$catalog" \
  5af3acc7b4ca01b3e59e6e4d2a4d006ce3e65262db2771bcfc41911e1a58cfca "$ROW119_ORIGINAL" \
  c47584f5ae0a24719cd35afa7421476918254087efd0fef9b533b9a7f9adb46a "$ROW119_CONVERTER" \
  | sha256sum --check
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

original_symbol=$("$llvm/llvm-readobj" --notes "$ROW119_ORIGINAL" | awk '/^    \.name:/ && !n++ {print $2}')
test -n "$original_symbol"
for lto in OFF ON; do
  build="$out/build-$lto"
  mkdir -p "$out/$lto"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for run in first repeat; do
    base="$out/$lto/$run"
    "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
      --output "$base.s" --solution-index 119 --narrow-split-workspace 2 \
      --launch-abi standalone-v3-136
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  for ext in s o hsaco; do cmp "$out/$lto/first.$ext" "$out/$lto/repeat.$ext"; done
  candidate="$out/$lto/first.hsaco"
  llvm_symbol=$("$llvm/llvm-readobj" --notes "$candidate" | awk '/^    \.name:/ && !n++ {print $2}')
  test -n "$llvm_symbol"
  log="$out/$lto/verify.tsv"
  "$out/k0-bench" --gfx942-row119 verify "$ROW119_ORIGINAL" "$original_symbol" \
    "$candidate" "$llvm_symbol" "$ROW119_CONVERTER" | tee "$log"
  test "$(grep -c '^row119_verified' "$log")" -eq 10
done
```

The host code compiles and links with Clang 20 and ROCm 7.2.4. The exact
five HIP fixtures passed bounds-checked CPU replay against the pinned
original and both device LTO images, including the outer guards and FP16
output bits. Both shifted-workspace faults still fail the relevant
checks. Hardware verification is pending.
