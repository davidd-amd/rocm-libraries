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
