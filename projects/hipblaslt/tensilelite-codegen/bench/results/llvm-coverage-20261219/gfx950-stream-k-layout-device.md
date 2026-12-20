# Verify alternate-layout gfx950 Stream-K kernels on hardware

The HIP runner can compare the original and LLVM kernels for HSS rows 158
and 169. Both callers use the same operand packing, 216-byte packet and
FP32 workspace reference as the CPU test. Row 158 stores A along M and B
along K. Row 169 stores both inputs along K.

The host runner builds with Clang 20 and ROCm 7.2.4. Bounds-checked CPU
replay passed the aligned and batched cancellation cases for each
original and both LLVM device-LTO builds. Each row and image matched
32,710 FP32 outputs, 130,840 FP32 partials, flags and allocation guards.
The cases use active beta, scale, FP32 bias and ReLU. The 24 earlier
HSS, HHS and BSS host fixtures and reference outputs retain their bytes.
Physical GPU correctness remains pending.

## Rebuild the originals

Use the [pinned toolchain and setup](gfx950-stream-k-device.md) to fill
`repo`, `component`, `out`, `sdk` and `llvm`, and build the HIP
runner and both LLVM generator configurations. Run this Bash script
on that checkout.

```bash
pin=507324fffa540b53e9e2d4da45ddce57742c5417
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/Origami
declare -A layouts=([158]=Ailk_Bljk [169]=Alik_Bljk)
declare -A catalog_hash=(
  [158]=f3b1a542022906863b6f851ad74d86aa811f0d1585f6267aa0233cf56bcff4a2
  [169]=e06812b5dd45ebb39e9d1abf50f957a5396b4f9fb4e6e5173ec7cd3cbf64dc6c
)
declare -A original_hash=(
  [158]=f6e78271f58ffbc2dfd563754bc633e70f9a79692540344ee0340361bc921541
  [169]=49d6bdc11adf6456ca1914dfc605e4766d7f5e6824543fafcdfd63733edebc34
)
writer="$out/writer"
if [[ ! -d "$writer" ]]; then
  git -C "$repo" worktree add --detach "$writer" "$pin"
fi
test "$(git -C "$writer" rev-parse HEAD)" = "$pin"
package="$writer/projects/hipblaslt/tensilelite"
tests="$package/tensilelite/Tests"
(cd "$package" && ROCM_PATH="$sdk" uv sync)
printf '%s  %s\n' 692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c \
  "$package/tensilelite/KernelWriterAssembly.py" | sha256sum --check

for row in 158 169; do
  catalog="$out/catalog-$row.yaml"
  base="$out/original-$row"
  file="gfx950_Cijk_${layouts[$row]}_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml"
  git -C "$repo" show "$pin:$logic/$file" > "$catalog"
  printf '%s  %s\n' "${catalog_hash[$row]}" "$catalog" | sha256sum --check
  PATH="$sdk/bin:$llvm:$PATH" ROCM_PATH="$sdk" HIP_PATH="$sdk" PYTHONHASHSEED=0 \
    PYTHONPATH="$package:$tests:$tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}" \
    LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    "$package/.venv/bin/python" -B - "$component/bench/prepare-gfx950-stream-k-row162.py" \
    "$row" "$catalog" "$base.s" <<'PYTHON'
import runpy
import sys

helper, row, catalog, assembly = sys.argv[1:]
source = runpy.run_path(helper)["EMIT_ROW"]
source = source.replace('row["SolutionIndex"] == 162', f'row["SolutionIndex"] == {int(row)}')
source = source.replace(" or name != sys.argv[3]", "")
sys.argv = [helper, catalog, assembly]
exec(source)
PYTHON
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  printf '%s  %s\n' "${original_hash[$row]}" "$base.hsaco" | sha256sum --check
done
```

## Compare correctness on gfx950

```bash
declare -A symbols=(
  [158]=tensilelite_stream_k5_split4_depth128_a_free_b_k
  [169]=tensilelite_stream_k5_split4_depth128_b_k
)
for row in 158 169; do
  original="$out/original-$row.hsaco"
  original_symbol=$("$llvm/llvm-readobj" --notes "$original" |
    awk '/^    \.name:/ && !n++ {print $2}')
  for lto in OFF ON; do
    mkdir -p "$out/$lto"
    base="$out/$lto/row-$row"
    "$out/build-$lto/generator-llvm-ordinary" --emit-k0-yaml "$out/catalog-$row.yaml" \
      --output "$base.s" --solution-index "$row" --stream-k-parts 4
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
    "$out/k0-bench" --stream-k-catalog verify "$row" \
      "$original" "$original_symbol" "$base.hsaco" "${symbols[$row]}"
  done
done
```

For each row and LTO run, expect four `stream_k_catalog_verified`
records. The original and LLVM each check the two workloads independently.
