# MI210 grouped K1 with prefetch disabled

The gfx90a 32×32 K/K row can generate a no-prefetch kernel for scalar, A-only, B-only, and A+B staging. All four use the shared LDS loop. Two-block prefetch remains the default. The prefetch 0, 1 and 2 variants are separate GPU timing cohorts.

## Select the kernel

```sh
"$GENERATOR" --emit-config k1-32x32-mfma16 --target gfx90a --output k1-pgr0-ab.s \
  --prefetch 0 --operand-layout b-k --lds-copy register128-ab
```

Use `register128` for A-only, `register128-b` for B-only, or omit `--lds-copy` for scalar. The change extends validation on the named full HSS row with DepthU32. The shared reducer stages the first block and stages the next active block after consuming and releasing the current one. Its LDS mapping, alignment checks and MFMA readers are shared with the prefetch 1 and 2 modes.

## What the checks show

The reference is the native writer for row 2 in `aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, code-object SHA-256 `72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366`.

In both LTO modes, the four no-prefetch images assemble and link for gfx90a, preserve all 29 native fields in the 144-byte argument packet, and repeat byte-for-byte through assembly, object and image. The sixteen previous prefetch 1 and 2 variants stay byte-identical through all three stages. The prefetch 0 scalar image also stays byte-identical to the prior scalar image. Fourteen other K0 and gfx942 K1 assembly comparisons pass.

Every no-prefetch image matches the pinned writer on 22 directed and 30 shared cases across packed and external launches. The shared cases verify 2,645,888 D values and 308,018 padding slots per image. Mixed epilogue checks pass, and the runner catches four route faults per image. Alternate wide layouts, unsupported depths and narrower output formats are rejected.

| Directed case | Scalar A / B | A-only A / B | B-only A / B | A+B A / B |
| --- | ---: | ---: | ---: | ---: |
| Aligned K224 128-bit lane loads | 0 / 0 | 896 / 0 | 0 / 896 | 896 / 896 |
| Aligned-stride K225 128-bit lane loads | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |

The lane counts match the prefetch 1 and 2 traces. All modes use 12,928 LDS bytes and have zero fixed private bytes. Code-object metadata reports 56–68 VGPRs at prefetch 0, 64–68 at prefetch 1 and 72–76 at prefetch 2. These figures cover the four staging choices and both LTO builds. [Assembly, object, image and resource receipts](gfx90a-k1-pgr0.tsv)

## GPU cohort

The same MI210 five-arm verifier can load a pinned native image and the four compiled prefetch-0 images. Use the same packed and external correctness fixtures and LTO settings as the other two cohorts. Report measurements by prefetch depth. A direct depth comparison requires a single device run that interleaves the depths on the same buffers and inputs.
