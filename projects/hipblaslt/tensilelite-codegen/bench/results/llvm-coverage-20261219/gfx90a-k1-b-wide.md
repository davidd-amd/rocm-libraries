# B-wide and A+B-wide staging for gfx90a grouped K1

The pinned gfx90a 32×32 K/K kernel has two verified opt-ins. B-only and A+B use 128-bit global loads for B and publish its half values into the existing LDS layout. Both pass CPU execution and repeatability in both device LTO modes. GPU timing remains open.

## What changes

Use the full HSS v3 launch for row 2 in `aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The pinned original HSACO SHA-256 is `72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366`. The two existing controls are the scalar default and `--lds-copy register128` for A-only. The new options are `--lds-copy register128-b` and `--lds-copy register128-ab`.

For B, one active lane loads eight contiguous K values for one column. The existing active-lane guard handles 128 vector groups in the 256-workitem tile. The publication step extracts the eight halves and writes each to the padded LDS address for `k * columns + column`, the same address used by the scalar producer. MFMA reads the same LDS tile. The A path reuses its existing vector grouping and publication.

The variant requires a complete M/N tile, K divisible by DepthU32, and 16-byte base and stride alignment for each operand it widens. B-only keeps loading B wide when A is odd or shifted. A+B takes the scalar path when either operand fails alignment. Both options remain scoped to the 32×32 gfx90a FP16-input, FP32-output K/K HSS request and prefetch 2.

## CPU proof

Native YAML and named scalar requests agree byte-for-byte. Scalar and A-only assembly also match their previous generator outputs. Across both LTO builds, every LLVM arm repeats exactly through assembly, object and linked image and preserves all 29 original metadata fields, the 144-byte packet, wave64 and 256-workitem dispatch limit. Both packed and external routes pass the numerical oracle and their shifted-A and missing-bias fault controls. Both builds pass four focused CTests each. The 5,284-row grouped source census and all 196 previous accepted assembly outputs agree exactly, along with 14 additional K0 and staging assembly comparisons. [Grouped assembly hashes](gfx90a-k1-b-wide-holdouts.tsv)

| Directed case | B-only A/B 128-bit lane loads | A+B A/B 128-bit lane loads |
| --- | ---: | ---: |
| Aligned K32 | 0 / 128 | 128 / 128 |
| Aligned K64, two batches | 0 / 512 | 512 / 512 |
| Odd or shifted A | 0 / 256 | 0 / 0 |
| Odd or shifted B | 0 / 0 | 0 / 0 |
| Aligned strides with K33, M edge or N edge | 0 / 0 | 0 / 0 |

The counts are observed for either launch route with WGM8/XCC1. The pinned original and each of the eight LLVM images match 20,352 D values and preserve 4,946 padding slots in the 18 directed checks. The B-only and A+B images also match the original writer’s outputs on all 22 shared MI210 case and route combinations in each LTO build. Each image matches 1,331,072 D values and preserves 155,986 padding slots across those cases.

| Arm | Static x4 global load sites | Static LDS write sites | Static wait sites off/on | Metadata VGPRs off/on |
| --- | ---: | ---: | --- | --- |
| Scalar | 0 | 16 | 21 / 21 | 76 / 76 |
| A-only | 3 | 24 | 32 / 32 | 72 / 76 |
| B-only | 3 | 40 | 30 / 30 | 76 / 76 |
| A+B | 6 | 32 | 32 / 31 | 72 / 76 |

All LLVM images report 12,928 LDS bytes, zero fixed private bytes and descriptor next-free VGPR 81. Static instruction counts include the scalar fallback branch. [Code-object and instruction evidence](gfx90a-k1-b-wide.tsv)

## Reproduce

```sh
for mode in register128-b register128-ab; do
  "$GENERATOR" --emit-config k1-32x32-mfma16 --target gfx90a --output "$mode.s" \
    --operand-layout b-k --lds-copy "$mode"
  "$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$mode.s" -o "$mode.o"
  "$LLVM_BIN/ld.lld" -shared --no-undefined "$mode.o" -o "$mode.hsaco"
  symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' "$mode.s")
  TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX90A_PROFILE" \
    "$mode.hsaco" "$symbol" --k1-operand-layout gfx90a b-k 32x32 f16 f32
done
```

## What needs GPU timing

Compare the pinned original and all four LLVM arms with the same uploaded buffers and both launch routes on MI210. Use aligned groups, A-only fallback, B-only fallback and K-tail groups so each guard is exercised independently. The two paths have different global-load and LDS publication patterns. Actual GPU times and LDS stall counters, when available, can show whether the wider B reads outweigh the scattered LDS writes for each workload.
