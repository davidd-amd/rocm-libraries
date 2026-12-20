# Compare row 165 workspace access on gfx950

The HIP runner compares the pinned HHS row 165 kernel and the scalar
and vector LLVM variants using the same matrices and launch packet.
It checks FP16 D bits, each valid FP32 partial, the queue flags and all
allocation guards. It also verifies the actual workspace address
alignment before dispatch.

| Correctness fixture | Workspace address mod 16 | Output elements | FP32 partials |
| --- | ---: | ---: | ---: |
| 256 × 32 × 512, one batch, coordinate markers and FP32 bias | 0 | 8,192 | 32,768 |
| 257 × 35 × 513, two batches, cancellation and FP16 bias | 4 | 17,990 | 71,960 |

Both fixtures use active beta, a scale vector and ReLU. Bounds-checked
CPU replay passed on the pinned original and both device-LTO builds of
both LLVM variants. The HIP host runner builds with Clang 20 and ROCm
7.2.4. Physical GPU correctness and timing remain pending.

## Build the three images

Use the [pinned toolchain and build guide](gfx950-stream-k-device.md)
for `repo`, `component`, `out`, `sdk`, `llvm`, the HIP runner and the two
LLVM builds. The [row 165 receipt](gfx950-stream-k-hhs-row165.md) pins the
writer and catalog. The [vector workspace receipt](gfx950-stream-k-hhs-workspace-vector.md)
contains the LLVM image hashes and emitted instruction counts.

```bash
pin=507324fffa540b53e9e2d4da45ddce57742c5417
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/Origami
catalog="$out/row165-hhs.yaml"
git -C "$repo" show "$pin:$logic/gfx950_Cijk_Alik_Bjlk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml" > "$catalog"
printf '%s  %s\n' 11fd84b6e2e8850eecabbc88970f630c6c9311f674ecb849eaa0c73bf75f6d70 \
  "$catalog" | sha256sum --check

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

base="$out/row165-original"
PATH="$sdk/bin:$llvm:$PATH" ROCM_PATH="$sdk" HIP_PATH="$sdk" PYTHONHASHSEED=0 \
  PYTHONPATH="$package:$tests:$tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}" \
  LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  "$package/.venv/bin/python" -B - "$component/bench/prepare-gfx950-stream-k-row162.py" \
  "$catalog" "$base.s" <<'PYTHON'
import runpy
import sys

helper, catalog, assembly = sys.argv[1:]
source = runpy.run_path(helper)["EMIT_ROW"]
source = source.replace('row["SolutionIndex"] == 162', 'row["SolutionIndex"] == 165')
source = source.replace(" or name != sys.argv[3]", "")
sys.argv = [helper, catalog, assembly]
exec(source)
PYTHON
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
"$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
original="$base.hsaco"
printf '%s  %s\n' 92a30cf4510122e77a02547fb4ca0b06cdc43d8a77bbb9f7aee3c4f8381fe4f2 \
  "$original" | sha256sum --check
original_symbol=$("$llvm/llvm-readobj" --notes "$original" |
  awk '/^    \.name:/ && !n++ {print $2}')

for lto in OFF ON; do
  mkdir -p "$out/$lto"
  generator="$out/build-$lto/generator-llvm-ordinary"
  "$generator" --emit-k0-yaml "$catalog" --output "$out/$lto/row165-scalar.s" \
    --solution-index 165 --stream-k-parts 4
  "$generator" --emit-config k0-128x32-sk5-split4-depth128-hhs-workspace-vector \
    --target gfx950 --output "$out/$lto/row165-vector.s"
  for arm in scalar vector; do
    base="$out/$lto/row165-$arm"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
done
```

## Verify both alignments

```bash
for lto in OFF ON; do
  "$out/k0-bench" --stream-k-row165-workspace verify "$original" "$original_symbol" \
    "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco"
done
```

For each LTO mode, expect two `row165_workspace_mod16` records with
residues 0 and 4, and six `stream_k_catalog_verified` records.

## Time one LTO configuration

Timing is a separate action. The runner rechecks both fixtures with all
three images before sampling. It times the aligned 256 × 32 × 512 case,
rotates the three arms across rounds, and checks output again after
the last sample. HIP event timing excludes host buffer resets.

```bash
lto=OFF
"$out/k0-bench" --stream-k-row165-workspace time "$original" "$original_symbol" \
  "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco" 6 60
```

Each `row165_workspace_sample` record gives the round, position, part
count, arm and elapsed microseconds.
