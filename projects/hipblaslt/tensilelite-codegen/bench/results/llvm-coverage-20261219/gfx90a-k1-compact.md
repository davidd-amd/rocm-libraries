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
