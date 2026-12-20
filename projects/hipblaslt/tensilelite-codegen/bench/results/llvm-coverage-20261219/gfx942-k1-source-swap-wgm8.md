# gfx942 A-M/B-K grouped WGM8 and stagger

Three HHS source rows use a launch schedule the existing LLVM kernels already understand. This patch admits those exact rows after the WGM1 SourceSwap patch. It adds three catalog aliases and reuses the existing typed programs byte for byte.

| Pinned HHS row | UID | Macro tile | D values matched across both routes and prefix checks |
| --- | --- | --- | ---: |
| 1866 | 0uR2vqNbCWOQ | 32×16 | 30,844 |
| 1873 | 0uR2vqNaxMcN | 16×16 | 15,836 |
| 1879 | 0uR2vqNaC1EC | 32×32 | 60,348 |

The source is `aquavanjaram_Cijk_Ailk_Bljk_HHS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. All three use FP16 A/B/C/D, FP32 accumulation, DepthU128, wave64, PGR2, GSU1, LocalSplitU1, 8/8 native read widths, SourceSwap=true, WGM8/XCC1 and StaggerU8 with stride 256 and mapping mode 1. The raw accumulation field is MultipleBuffer. At pinned GSU1, the host launches only the grouped kernel on both routes.

The pinned writer derives argument version 3 and defaults omitted universal and runtime stagger capabilities to true. The selector models those omissions only for the three exact schedule rows. An explicit false capability, version 2, changed schedule or incorrect compact packet is rejected. Other source profiles keep their previous validation.

## Host words and CPU evidence

The pinned host sets `internalArg0=0x20080001` and `internalArg1=0x4c010008` for the MI300X fixture with 304 compute units. The low word carries one split, and the high half encodes stagger 8, shift 0 and mapping 1. The other word encodes WGM8, XCC1 and the CU count.

The original writer and existing LLVM kernels read the same fields of the 29-field, 144-byte full packet. Both LTO builds match the original numerics with the packed and external records, non-square operands, a full WGM8 grid, a seven-workgroup prefix, mixed epilogues, and K=1539 to exercise the staggered reduction. A zero-stagger control passes too. All memory checks pass with ordinary operand bounds.

The scoped selector passes in both builds and grows the admitted grouped catalog from 215 to 218. Previous selections retain their exact inspection data, and the six row/LTO selections match the prior assembly bytes. GPU correctness and timing are pending. [Assembly receipts](gfx942-k1-wgm8-admitted.tsv)

## Reproduce row 1873

Use the pinned HHS YAML, either LTO build, and the scratch replay modes supplied with the preceding SourceSwap report.

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index 1873
"$GENERATOR" --emit-config k1-16x16-mfma16-hhs-a-m-b-k --target gfx942 \
  --output named.s --depth-u 128
cmp selected.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj selected.s -o selected.o
"$LLVM_BIN/ld.lld" -shared --no-undefined selected.o -o selected.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' selected.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" selected.hsaco \
  "$symbol" --gfx942-k1-source-swap-stagger8 f16 128 16x16
```
