# gfx942 grouped FP16 and BF16 coverage

The two selector patches grow the admitted pinned catalog from 76 to 102 YAML rows. All 26 additions reuse existing programs and preserve earlier assembly bytes. This census covers 16,659 rows from 22 HSS, HHS and BBS grouped catalogs at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.

| Change | New YAML rows | Added LLVM programs | Previous assembly outputs preserved |
| --- | ---: | ---: | ---: |
| Compact A-M/B-K read-width siblings | 12 | 0 | 152 across both LTO builds |
| Full K/N read-width siblings | 14 | 0 | 176 across both LTO builds |

The higher-coverage FP16 gaps change the operand layout on the full-epilogue path. The census has 66 A-M/B-N rows, 42 A-M/B-K rows and 31 K/K rows under the same screened MFMA16 tile, wave, depth, prefetch, workgroup and store constraints. Each layout needs its own native metadata and packed/external replay proof before admission.

## BF16 candidate

FreeSize BBS K/K row 1958, UID `0uR2vqgsDkaF`, is the one BF16 row matching the screened tile/depth/schedule constraints. It uses the 32×16 tile, MFMA16, DepthU128, a 128-workitem group and FP32/BF16 D bias. Its source is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml`. The newly captured original HSACO SHA-256 is `84b772e1cba7b16d0d554420beaadf93b56337d782a377c1c21b657df6d5cf46`.

The original has the full v3 29-field, 144-byte packet with BF16 pointer types at argument byte offsets 32 (A), 40 (B), 72 (D) and 80 (C). Its runtime bias selector remains at byte 120. The generator's full grouped packet currently covers FP16 A/B and FP32 or FP16 C/D. Extending it would require the typed BF16 packet layout, a K/K grouped request and replay of both native bias types. This row remains outside the admitted set.
