# Guarded 64-bit A loads for the MI210 write64 kernels

The wide-A option groups four FP16 values in each global A load for complete, aligned panels. It preserves the existing B loads, LDS writes, single-bank protocol and launch ABI. Bounds-checked replay passed all target cases. GPU timing is pending.

| Tile | Device LTO | Global load wave issues, write64 → wide A | Total wave issues, write64 → wide A | Wait wave issues, write64 → wide A | VGPR, write64 → wide A |
| --- | --- | ---: | ---: | ---: | ---: |
| 128×16 | Off | 155,648 → 57,344 | 3,265,024 → 2,211,328 | 89,600 → 89,600 | 128 → 140 |
| 128×16 | On | 155,648 → 57,344 | 3,312,128 → 2,260,480 | 89,600 → 89,600 | 124 → 136 |
| 16×128 | Off | 155,648 → 143,360 | 3,725,824 → 3,601,920 | 74,240 → 74,240 | 136 → 140 |
| 16×128 | On | 155,648 → 143,360 | 3,757,568 → 3,637,760 | 74,240 → 78,336 | 140 → 140 |

The counters are simulated wave instructions from the aligned K256 external launch with 256 workgroups. Each 64-bit A issue replaces four halfword issues. The four traces still have 36,864 LDS writes, 32,768 MFMA and 8,192 barriers. The LDS read counts stay 98,304 for 128×16 and 147,456 for 16×128. The linked images have 19,968 and 22,656 LDS bytes respectively, with zero private scratch. The split vector and scalar paths add static full-wait sites from five to eight. The table reports executed waits for the single aligned cohort.

## Eligibility and reuse

The wide path checks the effective A pointer for the current batch, the A stride in half elements, the K origin and the full panel bounds. The pointer must align to eight bytes, the stride and K origin must be divisible by four, and the full M tile and K64 panel must be in bounds. These conditions keep every lane's four-half read inside the live matrix. A failing condition selects the existing individually predicated halfword loads. B follows the same scalar path after the A alternatives join. The PGR2 loop, `publish_lds`, wave-fragment reads and barriers retain their implementations.

This experiment reuses LLVM's existing aligned vector load and factors the existing pointer/stride, tile and K checks and fragment join into shared helpers. The generator change adds 95 C++ lines and removes 42 across five files, including 11 typed application lines. The two native catalog rows still select the existing baseline.

## Checks

- Both LTO builds assemble and link deterministic gfx90a images and match native rows 123 and 170 for the compact 104-byte kernarg. The packed and external record strides stay 88 and 196 bytes.
- All 60 image/fixture checks match native outputs, padding and guards on both launch routes. They include 524,288 aligned K256 outputs per route, asymmetric tails and batches, and hand-selected alignment and boundary cases.
- The shifted A pointer, odd A stride, M edge and K63 issue zero wide A loads. An eight-byte-aligned A suballocation offset by eight bytes from a 16-byte boundary still takes the wide path. Shifted B and N edge keep A wide. K65 widens its complete first panel and uses scalar loads for the tail.
- The ISA control-flow checker verifies that readers complete before reuse of the same LDS bank and that writes complete before readers start. Two ordering fault mutations are rejected in every image.
- Four earlier write64 assemblies, 32 two-bank and scalar single-bank assemblies, and 36 other named controls are byte-identical. The wide-A configuration builds on the write64 generator in 3d3f088c1f2.

```bash
generator-llvm-ordinary \
  --emit-config k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-write64-wide-a \
  --target gfx90a --output k1-wide-a.s
```

Use `16x128` for row 170. The [wave traces](gfx90a-k1-wide-a-wave-issues.tsv) include the 8-byte alias case. The [MI210 device recipe](gfx90a-k1-single-bank-lds-device.md) adds an opt-in four-arm comparison with K128 and K256 timing cohorts. All timings require a physical GPU run.
