# Reuse quad workspace for gfx950 BSS row 166

The original BSS row 166 and the two named LLVM profiles agree on the FP32
workspace and D for native BF16 inputs in bounds-checked CPU replay. The new
quad profile uses the same four-lane exchange as HHS row 165. The named scalar
profile gives the same row a comparison case. Device correctness and timing
remain pending.

## Source and launch ABI

The pinned gfx950 Origami T/T BSS catalog at ROCm Libraries commit
`507324fffa540b53e9e2d4da45ddce57742c5417` has SHA-256
`91e18f4e69f679b254a9d3f01fffbad439a70aa2715625bee79f2ac749877a6b`.
SolutionIndex `166`, UID `0uR2gHou2Pme`, uses a 128 × 32 tile, DepthU128,
MFMA16×16×32, four-part Stream-K and four FP32 values per packed workspace slot.
The wave size is 64 and the workgroup holds 256 threads. Native `.s`, `.o` and
`.hsaco` repeat byte for byte.

Both LLVM profiles reproduce all 41 argument records in the native 216-byte
packet. The BF16 A and B pointers are at bytes 32 and 40. The FP32 workspace,
D and C pointers are at bytes 104, 112 and 120. The LLVM paths compose the
existing BF16 argument layout and operand path with the 128 × 32 packed
workspace. The quad profile selects the shared quad-permute implementation.

## CPU checks and assembly

Four fixtures check 75,177 FP32 D values and their partials with the workspace
both aligned and four bytes past a 16-byte boundary. An independent marker
fixture checks 6,755 outputs and distinguishes the row, column and part in the
packed workspace. Tests check D padding, counter and workspace guards, active
beta, scale, FP32 bias, ReLU and null operands at zero alpha. Seven invalid
packets leave D, workspace and flags untouched in both LLVM paths.

| Static metric | Scalar OFF | Quad OFF | Scalar ON | Quad ON |
|---|---:|---:|---:|---:|
| 128-bit workspace loads / stores | 0 / 0 | 64 / 16 | 0 / 0 | 64 / 16 |
| Quad-permute moves | 0 | 304 | 0 | 304 |
| `s_waitcnt` sites | 37 | 96 | 38 | 98 |
| VGPRs | 204 | 204 | 220 | 196 |

Each image has eight workgroup barriers, two cache writebacks, two
invalidations, two wrapping atomics, 11,012 bytes of LDS and zero scratch.
All 58 existing named outputs and ten admitted HHS/BSS catalog outputs
compare byte for byte across the two LTO builds. BSS row 166 is selected
through the named command.

| Linked image | SHA-256 |
|---|---|
| Pinned writer | `d4b791999e30c24127f96879193541e5684f89639dc08707e944ed4f0ce83296` |
| Scalar LLVM OFF | `f380239456e2f30fb148ee8f39f7c8d7379c3f2c2f26087e526b246fb98eaef5` |
| Quad LLVM OFF | `0ee8505f23171bffeea3667e001e208f8582fa16c554cd924e9e10458e24cef4` |
| Scalar LLVM ON | `57f21376e781502f77783ff44706efd3514151a8c919b6e34d077c8c14555142` |
| Quad LLVM ON | `4c71284586abb1a61962b7a25b89fce89516d18c06dcef222a0ab3a354cef1b1` |

```bash
"$build/generator-llvm-ordinary" --emit-config k0-128x32-sk5-split4-depth128-bf16 \
  --target gfx950 --output "$out/row166-bss-scalar.s"
"$build/generator-llvm-ordinary" --emit-config k0-128x32-sk5-split4-depth128-bf16-workspace-quad \
  --target gfx950 --output "$out/row166-bss-quad.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Compare three code objects on gfx950

Set up the pinned ROCm toolchain, two LLVM builds, HIP runner and writer
worktree using the [row 165 device handoff](gfx950-stream-k-hhs-workspace-device.md).
Keep its `repo`, `component`, `out`, `sdk`, `llvm`, `package` and `tests`
variables. Capture the BSS source row from that same pinned writer.

```bash
pin=507324fffa540b53e9e2d4da45ddce57742c5417
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/Origami
catalog="$out/row166-bss.yaml"
git -C "$repo" show "$pin:$logic/gfx950_Cijk_Alik_Bjlk_BSS_BH_BiasS_HAS_SAV_UserArgs.yaml" > "$catalog"
printf '%s  %s\n' 91e18f4e69f679b254a9d3f01fffbad439a70aa2715625bee79f2ac749877a6b \
  "$catalog" | sha256sum --check
base="$out/row166-bss-original"
PATH="$sdk/bin:$llvm:$PATH" ROCM_PATH="$sdk" HIP_PATH="$sdk" PYTHONHASHSEED=0 \
  PYTHONPATH="$package:$tests:$tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}" \
  LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  "$package/.venv/bin/python" -B - "$component/bench/prepare-gfx950-stream-k-row162.py" \
  "$catalog" "$base.s" <<'PYTHON'
import runpy
import sys

helper, catalog, assembly = sys.argv[1:]
source = runpy.run_path(helper)["EMIT_ROW"]
source = source.replace('row["SolutionIndex"] == 162', 'row["SolutionIndex"] == 166')
source = source.replace(" or name != sys.argv[3]", "")
sys.argv = [helper, catalog, assembly]
exec(source)
PYTHON
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
"$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
original166="$base.hsaco"
printf '%s  %s\n' d4b791999e30c24127f96879193541e5684f89639dc08707e944ed4f0ce83296 \
  "$original166" | sha256sum --check
symbol166=$("$llvm/llvm-readobj" --notes "$original166" | awk '/^    \.name:/ && !n++ {print $2}')

for lto in OFF ON; do
  mkdir -p "$out/$lto"
  generator="$out/build-$lto/generator-llvm-ordinary"
  name=k0-128x32-sk5-split4-depth128-bf16
  for arm in scalar quad; do
    base="$out/$lto/row166-bss-$arm"
    profile=$name
    if [[ $arm == quad ]]; then profile="$name-workspace-quad"; fi
    "$generator" --emit-config "$profile" --target gfx950 --output "$base.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  "$out/k0-bench" --stream-k-row166-workspace verify "$original166" "$symbol166" \
    "$out/$lto/row166-bss-scalar.hsaco" "$out/$lto/row166-bss-quad.hsaco"
done
```

Each build should report an actual workspace residue of 0 and 4 modulo 16
and three `stream_k_catalog_verified` records for each fixture. The cases
check the same 26,182 FP32 D values and 104,728 FP32 partials for each image,
plus counters and guards. Both use BF16 inputs and active FP32 bias, scale,
beta and ReLU.

Run timing once device verification passes. The timing action checks both
alignments again before collecting samples on the aligned fixture and checks
output and workspace again afterward. The warmup and sample counts must be
positive multiples of six. Each arm appears twice in each position and three
times after each other arm per cycle, including round boundaries.

```bash
lto=OFF
"$out/k0-bench" --stream-k-row166-workspace time "$original166" "$symbol166" \
  "$out/$lto/row166-bss-scalar.hsaco" "$out/$lto/row166-bss-quad.hsaco" 6 60
```

The `row166_workspace_sample` records give the round, position, four-part
count, arm name and elapsed microseconds from HIP events.
