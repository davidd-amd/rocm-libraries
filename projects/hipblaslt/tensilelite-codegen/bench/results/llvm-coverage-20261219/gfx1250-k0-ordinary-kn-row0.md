# gfx1250 scalar ordinary K/N HSS row 0

The named K/N K0 now emits the pinned ordinary 256×128 geometry using the existing four-wave 8×4 WMMA reduction and output builders. It has the same 176-byte v3 launch ABI as the original and matches the original's FP32 outputs through both LLVM device LTO modes. The named profile uses scalar operand staging.

## Exact source and launch

The native reference is GridBased row 0, UID `0uU7R8rX4YL5`, under writer revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The policy explicitly selects that row for M128×N128×batch1×K128 with all leading pitches 128. The pinned SHA-256 of its linked image is `a57135a7d2f3044c1256f58b759809b8d60c18ae64fa2f2f2adb5286a30d4a6d`. The pinned assembly normalizes four redundant low-half annotations on FP16 bias reads before assembly.

The request specifies FP16 A/B, FP32 C/D, 256×128 macro-tile, DepthU64, PGR2 and four wave32 waves. The ordinary launch uses `0x01200001` for GSU1 and stagger32/shift1 and `0x18010008` for WGM8/XCC1 and 96 CUs. It retains inline alpha and the optional vector scale. No K/K device-alpha behavior is admitted by this named configuration.

## Verified results

| Check | Both LTO modes |
|---|---:|
| Actual source-selected input, exact FP32 D plus padding | 16,384 + 24 |
| Full M256×N128×K128 | 32,768 + 2,072 |
| M257×N129×batch2×K129 | 66,306 + 3,918 |
| Bias FP16 and FP32, vector scale and active ReLU | 646 per variant |
| ReLU disabled negative control | 324 changed output cells detected |

The first three fixtures use buffer bounds checking, addresses above 4 GiB and the simulator's race plugin. The platform-dependent descriptor records 695 VGPRs, zero LDS, zero private scratch and zero VGPR spills in both LLVM builds. The writer has 894 VGPRs, 112 KiB LDS and zero private scratch. These are code-object properties. Physical-device behavior and performance remain unmeasured.

The 33 ordered argument fields, packet alignment, wave size and workgroup size match the original. Assembly, relocatable object and linked ELF repeat exactly within each LTO mode. PGR1 and changing the A storage axis both reject and leave no assembly. The held 16×16 device-alpha, 256×128 grouped HHS K/N and StaticGrid row30 still emit byte-identical assembly in both modes.

| Device LTO | LLVM linked image SHA-256 |
|---|---|
| Off | `2372a20f82537000f8f7c0a21b4402f27b23b35ffb84ec15c8f7dc73745114b8` |
| On | `0d4e870a254501096f1b97c0d0b51b6c09e8ccc6fe5ebe9491ea19a64a1f35f6` |

The production change makes the existing common traversal accept the
typed ordinary 8×4 fragment grid. The same reduction and output builders
process the launch arguments.

## Reproduce

The assembly CTest checks the 176-byte launch, byte repeatability and
invalid requests. With the gfx1250 rocJitsu runner configured, the numeric
CTest covers the six fixtures below. Set
`TL_GFX1250_K0_KN_HSS_ROW0_NATIVE` to the pinned original to include the
exact native metadata and replay comparisons.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k0-gfx1250-kn-hss-row0(-rocjitsu)?$'
```

Use the pinned ROCm 7.2.4 AMD LLVM toolchain and the simulator profile for
gfx1250. Set `NATIVE` to the exact original image and `NATIVE_SYMBOL` to its
exported symbol. Repeat with each device LTO build.

```bash
"$GENERATOR" --emit-config k0-256x128-depth64-wmma32 --target gfx1250 --output row0.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row0.s -o row0.o
"$LLVM_BIN/ld.lld" -shared --no-undefined row0.o -o row0.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' row0.s)

for fixture in exact full edge vector zero-alpha zero-beta; do
    TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX1250_PROFILE" "$NATIVE" "$NATIVE_SYMBOL" \
        --gfx1250-catalog-row0 default "$fixture"
    TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX1250_PROFILE" row0.hsaco "$symbol" \
        --gfx1250-catalog-row0 default "$fixture"
done
```

## Zero host alpha and beta

The batched edge also passed with alpha zero and null A/B, and with beta zero and null C. The pinned writer and both LLVM LTO builds each matched 66,306 FP32 values and preserved 3,918 padding slots with bounds and race checks. The full fixture issues 512 WMMA instructions in each image. The model counts 11,088 total wave instructions for the native image, 106,760 for LLVM with LTO off and 116,840 with LTO on. [Modeled instruction counts](gfx1250-k0-ordinary-kn-row0-model.tsv)
