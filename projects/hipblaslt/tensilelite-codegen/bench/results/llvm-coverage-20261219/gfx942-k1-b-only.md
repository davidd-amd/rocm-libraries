# B-only wide staging for gfx942 grouped K1

The pinned gfx942 16×16 K1 kernel now has a B-only 128-bit staging choice. It keeps wide B loads when A has an odd stride or a shifted base. Both LTO builds preserve the native launch ABI and match the pinned writer on the shared fixtures. GPU timing is pending.

## Select B-only staging

```sh
"$GENERATOR" --emit-config k1 --target gfx942 --output k1-b-only.s --lds-copy register128-b
```

The existing `register128` flag selects A+B on this row. Omitting the flag selects scalar staging. All three use FP16 inputs, FP32 output and accumulation, DepthU32, prefetch 2 and the full HSS launch packet. A is contiguous along K and B is contiguous along N. For B, both choices use the existing contiguous N-group load, LDS publication and MFMA read path. The generator selects the existing B-K remap only when the request says B is K-contiguous.

## What the checks show

The native reference is HSS row 0 in `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its HSACO SHA-256 is `df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602`.

Both B-only images assemble and link for gfx942 and match all 29 native v3 fields in the 144-byte kernel packet. Both preserve the wave64 and 64-workitem launch limits. Assembly, object and image bytes repeat exactly. The existing scalar and A+B artifacts stay byte-identical in both builds, as do all 24 gfx90a grouped staging and prefetch assembly variants and six K0 holdouts.

Each image matched the pinned writer on 22 shared packed and external checks. These cover 332,736 output values and 82,066 untouched padding slots. The 18 directed checks count issued wide loads in each uploaded operand range and verify arithmetic and bounds. Both B-only images also pass mixed epilogues and four injected route faults each. Unsupported shapes, layouts, targets and launch formats stay outside this opt-in.

| Directed case | B-only 128-bit A / B lane loads |
| --- | ---: |
| Aligned K32 | 0 / 64 |
| K64, two batches with only the first B base aligned | 0 / 128 |
| Odd A stride or shifted A base | 0 / 128 |
| Odd B stride, shifted B base, K tail, M edge or N edge | 0 / 0 |

## Static code evidence

| Arm | 128-bit global load sites | Scalar FP16 load sites | Wait sites | LDS write sites | VGPR off / on |
| --- | ---: | ---: | ---: | ---: | ---: |
| Scalar | 0 | 49 | 21 | 32 | 112 / 104 |
| A+B | 6 | 49 | 34 | 34 | 108 / 100 |
| B-only | 3 | 73 | 39 | 50 | 108 / 100 |

All images use 6,528 LDS bytes and zero fixed private bytes. B-only and A+B use the same VGPR counts, and the B-only LTO-on image uses six more SGPRs. Static counts include the fallback branch. The device comparison can test whether keeping wide B loads when A is unaligned offsets the extra scalar load and LDS write sites. [Artifact hashes and resource metadata](gfx942-k1-b-only.tsv)
