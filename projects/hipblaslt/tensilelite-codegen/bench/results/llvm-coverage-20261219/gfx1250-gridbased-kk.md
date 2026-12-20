# gfx1250 GridBased K/K one-wave reuse

One typed LLVM request now covers both alpha sources for the real gfx1250 GridBased 16×16 K/K HSS solution. It uses the existing one-wave WMMA reduction, launch router and output builder. The new work is the device-scalar alpha dispatch at the existing argument boundary. Both device LTO modes match the pinned original's numerical results and launch fields.

## Pinned row and nearby cohorts

The source is ROCm Libraries revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, row 1, UID `0uU7R9E4dYP8`, in `gfx1250/gfx1250/GridBased/gfx1250_Cijk_Alik_Bljk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml`. It uses FP16 A/B, FP32 accumulation and C/D, K-contiguous operands, one wave32 workgroup and DepthU64 with two-block prefetch. The exact compact catalog key is `[1,1,1,1,1,1,1,1]` with IndexOrder `[2,3,0,1]`. The writer emits a 176-byte v3 packet with 33 fields. The pinned SDK needs the same two low-half source spelling adjustments used for the other one-wave GridBased writers. [Source, writer and image hashes](gfx1250-gridbased-kk-native.json)

| GridBased cohort | Records | Reuse evidence |
|---|---:|---|
| Ordinary HSS 16×16 | 4 | The three earlier operand layouts and this K/K row use the one-wave builder. Only K/K advertises device-scalar alpha. |
| Ordinary HSS 256×128 | 4 | The 8×4 WMMA fragments per wave exceed the current four-entry operand arrays. |
| Grouped HHS or HSS | 24 | Packet routing and deeper reduction blocks require separate proof. |
| HHS gradient | 16 | Source variants require bias reduction or E/activation-gradient work. |

The screen covers 48 records across the 28 actual HSS/HHS GridBased paths, including the legacy YAML list layout. [Per-record catalog screen](gfx1250-gridbased-kk-screen.tsv)

## What the new request changes

The source declares `UseScaleAlphaVec: 5`. The host reserves bit 11 of the packed GSU word for device-scalar alpha. When this bit is clear, the kernel takes inline alpha and the existing optional device-vector scale. When it is set, the named request clears the bit before decoding the split count, requires a strided GSU1 launch, and reads a single FP32 alpha from the existing `AddressScaleAlphaVec` field at byte 104. It then clears the vector-scale input before computing effective K and generating the existing output. A null scalar pointer or unsupported route exits before reading matrix data. The pinned host encodes the flag in `ContractionSolution.cpp` at line 1888, and the original writer selects the scalar load in `KernelWriterAssembly.py` at line 3409.

The source-derived capability is exposed by the named request. The older typed K/K request exercises its original host/vector ABI. In the earlier scalar replay, that request interpreted bit 11 as a split-count bit and failed the CPU bounds check.

## Verify on the CPU

With the patch applied and the chosen device LTO build in `build`, run:

```bash
"$build/generator-llvm-ordinary" --emit-config k0-16x16-depth64-wmma32-kk-device-alpha \
  --target gfx1250 --output "$out/kernel.s"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$out/kernel.s")
export TL_ROCJITSU_CHECK_BUFFERS=1
"$runner" "$gfx1250_profile" "$out/kernel.hsaco" "$symbol" --gfx1250-catalog-row1 b-k
"$runner" "$gfx1250_profile" "$out/kernel.hsaco" "$symbol" --gfx1250-grid-kk-device-alpha
"$runner" "$gfx1250_profile" "$out/kernel.hsaco" "$symbol" --gfx1250-grid-kk-device-alpha-reject
```

The host/vector replay matches 7,403 D values, including the exact compact 1×1×1 case, batched edges, long and partial K, null operands on zero alpha, null C on zero beta, and vector scale with FP16/FP32 bias and ReLU. The scalar replay passes one mapped FP32 value, either 0.5 or negative zero, with inline alpha set to 2. Both cases match all 646 D values and 286 padding slots. Six malformed scalar packets leave D unchanged with all input buffers unmapped. Both builds reproduce the assembly, relocatable ELF and linked HSACO within each LTO mode. [Positive and negative proof](gfx1250-gridbased-kk-proof.tsv)

The 43 earlier code configurations in the scoped holdout produce byte-identical assembly in both LTO modes.
