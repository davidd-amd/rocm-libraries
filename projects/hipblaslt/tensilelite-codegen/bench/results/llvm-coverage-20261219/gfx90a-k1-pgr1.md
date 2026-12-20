# MI210 grouped K1 prefetch depth

The gfx90a 32×32 grouped K/K kernel can use one-block prefetch with scalar, A-only, B-only, or A+B 128-bit staging. All four choices have linked CPU evidence in both LTO modes. The existing two-block choices remain the defaults. MI210 timing is pending.

## What changes

The request uses the existing `global_read_prefetch::next_block` option. The LDS reducer loads the next 32-wide K block into registers during the current iteration and publishes it into the next LDS bank. It reuses the same B lane-to-LDS mapping, LDS allocation and MFMA operand reads at both prefetch depths. The added validation admits prefetch 1 for the three wide choices on the named gfx90a full HSS, FP16-input and FP32-output row with DepthU32 and K/K layout. The scalar choice already accepted it.

```sh
"$GENERATOR" --emit-config k1-32x32-mfma16 --target gfx90a --output k1-pgr1-ab.s \
  --prefetch 1 --operand-layout b-k --lds-copy register128-ab
```

This uses the existing option order. Use `register128` for A-only, `register128-b` for B-only, or omit `--lds-copy` for scalar. The comparison uses one compiled native writer image for row 2 in `aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its SHA-256 is `72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366`.

## What the checks show

All eight prefetch-1 images assemble and link for gfx90a, preserve the original 29 launch fields in the 144-byte packet, and reproduce assembly, object and code-object bytes on a second generation. The eight prefetch-2 assemblies, objects and code objects match the pre-change generator byte-for-byte. The selected native YAML row still produces the named scalar prefetch-2 LLVM assembly. Fourteen additional K0 and gfx942 K1 assemblies match the previous generator exactly.

Each prefetch-1 image matches the pinned writer in all 22 directed and 26 shared MI210 case and route combinations. The directed set includes seven full blocks at K224 and a K225 drain with 16-byte A and B strides. The shared set checks 2,641,792 D values and 307,026 untouched padding slots per image. Packed and external mixed-epilogue and route-fault checks pass. Unsupported wide prefetch 0, alternate layouts and unsupported depth and type combinations are rejected.

| Aligned K224, 32×32 | Scalar | A-only | B-only | A+B |
| --- | ---: | ---: | ---: | ---: |
| 128-bit A and B lane loads at either prefetch depth | 0 / 0 | 896 / 0 | 0 / 896 | 896 / 896 |
| Static 128-bit load sites at prefetch 1 | 0 | 2 | 2 | 4 |
| Static 128-bit load sites at prefetch 2 | 0 | 3 | 3 | 6 |

The K225 aligned-stride tail has zero wide loads in all cases. Independent odd strides, base shifts and tile edges also trigger the expected operand fallback. Each image uses 12,928 LDS bytes and has zero fixed private bytes. Prefetch 1 uses eight fewer VGPRs in every matched pair. The wide choices report two additional SGPRs, and their static wait counts change by −1 to +2. Instruction site counts describe the generated code, including fallback branches.

## Device comparison

Run the five-arm MI210 verifier separately for prefetch 1 and 2 using the same pinned native image, both LTO builds and the same packed and external cohorts. Verify both depths first, then measure latency for aligned records, isolated A and B misalignment, and K tails. The CPU traces establish load width and guard behavior. The device run determines how the schedule changes performance.
