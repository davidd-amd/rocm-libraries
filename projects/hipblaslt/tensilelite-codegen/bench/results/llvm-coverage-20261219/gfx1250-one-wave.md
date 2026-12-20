# gfx1250 one-wave ordinary WMMA from real catalog geometry

**The named 16×16 standalone prototype reproduces three ordinary
GridBased HSS references with device LTO off and on.** It reuses
the existing wave32 WMMA and register prefetch code, sees the same
33 launch fields in a 176-byte packet, and matches the independent CPU
output in the K/N, M/N and M/K operand layouts. The prototype
is explicit through `--emit-config k0-16x16-depth64-wmma32`.
YAML selection remains outside this slice.

| Scope | Result |
| --- | --- |
| Pinned gfx1250 HSS/HHS survey | 8,451 rows across 39 catalogs. Eight ordinary GSU1, LSU1 and StreamK0 HSS rows are in GridBased files. Four are 16×16, and four are 256×128. |
| Pinned Equality catalogs | Three HHS files, 1,529 rows, zero ordinary rows. All use StreamK tile processing, StaticGrid work assignment, GSU0 and PartialsBuffer. |
| Nearest Equality geometry | A-M/B-K HHS row 26, UID `0uZr0wJDoYJC`, is 64×32, 128 threads, DepthU64 and PGR2. Its writer assembly declares 41 fields, 216 argument bytes and 30 preloaded dwords. |
| Ordinary prototype | 16×16, a single 32-lane wave, DepthU64 and PGR2 with FP16 A/B and FP32 C/D. The CLI rejects prefetch 1 and narrow C/D. |
| Numerical checks per layout and build | Six ordinary cases match 6,110 D cells and 2,302 padding slots. Two active epilogue cases match another 1,292 D cells, use FP32 and FP16 bias, row scale and ReLU, and detect disabled ReLU. |
| Existing code generation | 36 named gfx1250 K0 and K1 snapshots remain byte-identical across both LTO settings. |
| CTest | The gfx1250 K0 kernel and rocJitsu integration checks passed in both builds. |

The modern Equality files omit the legacy `StreamK` field. Detect their
persistent schedule from `TileProcessingStrategy` and `WorkAssignment`.
The first packet difference is an `AddressFlags` pointer at byte 64,
where the ordinary packet stores alpha. Iteration count, divider
parameters and grid assignment follow it.
The nearest ordinary GridBased row uses a different packet, physical
group size and launch schedule. The three covered GridBased rows all
use vector alpha scale. The fourth 16×16 GridBased row uses
`UseScaleAlphaVec: 5`, which also describes a device-scalar alpha path
outside these proofs.

## Writer source and compiler result

Catalog and writer both come from ROCm Libraries
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Native
rocisa from `507324fffa540b53e9e2d4da45ddce57742c5417` has the
same tracked RocISA files as that writer pin. The test compiler is
ROCm 7.2.4 AMD LLVM 22 revision
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

The exact writer assembly from each GridBased row uses
`v_cvt_f32_f16 v12, v12.l` in two FP16 bias paths. Pinned
`llvm-mc` rejects the explicit low-half suffix on gfx1250 and
accepts `v_cvt_f32_f16 v12, v12` as the low-half e32 operation.
The normalized reference preserves all other assembly text.
Both versions and the assembler errors are retained. [Artifact hashes](gfx1250-one-wave.tsv). The FP16 bias
replay exercises the normalized conversion. The Equality writer also
hits half-register assembler errors in its narrow output paths. Its
metadata and catalog schedule are available for inspection.

| Layout | GridBased source stem | Exact source UID and index |
| --- | --- | --- |
| A-K/B-N | `gfx1250_Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs` | `0uU7R8rXk1un`, row 1 |
| A-M/B-N | `gfx1250_Cijk_Ailk_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs` | `0uU7R8Hqtb7Q`, row 1 |
| A-M/B-K | `gfx1250_Cijk_Ailk_Bljk_HSS_BH_Bias_HA_S_SAV_UserArgs` | `0uU7R8ZLmmm5`, row 1 |

The packet has `0x01200001` for GSU1 and stagger32/shift1/M
selection and `0x18010008` for WGM8/XCC1/96-CU mapping.
The writer uses TDM and 8,192 bytes of LDS. The new named kernel
uses the reusable register-prefetched WMMA loop with zero LDS. All
profiles declare zero private scratch. The original preloads 26
argument words and LLVM loads them in the body. The 33 named
arguments, offsets, address spaces, values and sizes match.
The startup descriptor fields differ. No hardware timing was measured.

## Reproduce the named configuration

Build the standalone LLVM generator against the pinned tools and use
the regular gfx1250 wave32 simulator profile. Run both LTO builds.

```sh
"$build/generator-llvm-ordinary" --emit-config k0-16x16-depth64-wmma32 \
  --target gfx1250 --output "$out/kernel.s" --operand-layout a-free-b-k
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
symbol=$("$llvm_bin/llvm-readobj" --notes "$out/kernel.hsaco" | awk '/^    \.name:/{print $2; exit}')
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx1250_profile" "$out/kernel.hsaco" "$symbol" \
  --gfx1250-catalog-row1 a-free-b-k
ctest --test-dir "$build" -R '^llvm-k0-gfx1250-(kernel|rocjitsu)$' \
  --no-tests=error --output-on-failure
```

Omit the operand flag and pass `default` to replay for A-K/B-N. For
A-M/B-N use `a-free` for both.
