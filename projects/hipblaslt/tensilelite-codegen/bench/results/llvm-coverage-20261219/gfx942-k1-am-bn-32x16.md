# gfx942 grouped A-M/B-N at 32×16

Twelve pinned source rows use the shared grouped generator at 32×16, with A contiguous along M and B along N. Two typed application requests expose the existing MFMA16 geometry and full epilogue with FP32 or FP16 C/D.

## Catalog and request

The rows are in `aquavanjaram_Cijk_Ailk_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` under `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Each uses 128 workitems, wave64, two waves along M, PGR2, GSU1, LocalSplitU1, WGM1/XCC1 and the full D bias, scale and activation epilogue. Both use FP16 A/B and FP32 accumulation. HSS uses FP32 C/D, and HHS uses FP16 C/D.

| DepthU | Rows in each catalog | Native A/B read widths in order |
| --- | --- | --- |
| 32 | 4, 5 | 8/4, 8/1 |
| 64 | 36, 37 | 8/8, 8/1 |
| 128 | 65, 66 | 8/8, 8/1 |

The selector checks each row's index, UID, shape, depth, C/D format, native read widths and full grouped schedule. The named A-M/B-N options use the same MFMA16 geometry factory as the earlier 32×16 request and the same typed full packet builder as 16×16 A-M/B-N. The previous generic 32×16 A-free request emits identical FP32 C/D assembly at DepthU32. With FP16 C/D, its assembly differs only in the metadata for C and D, which the new typed request declares as FP16. The existing deeper generic request expects K/N, so the A-M/B-N cases reuse the full packet and shared reduction through the new typed app entries. The names are `k1-32x16-mfma16-a-m-b-n` and `k1-32x16-mfma16-hhs-a-m-b-n`. Both use the existing `--depth-u` option for 64 and 128. The launch retains the 29-field, 144-byte version 3 packet, 124-byte packed records and 196-byte external records.

## Proof

Generate the native images using `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Build the standalone generator with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e` in both device LTO modes.

The shared CPU replay checks the packed and external routes, FP32 and FP16 D bias, alpha scaling, activation, K=0, alpha=0, tiles crossing M/N boundaries, batches, odd strides and tails around one and two reduction blocks. It compares D and its padding and guard bytes, the unchanged argument records and a seven-workgroup prefix. Deliberate shifted A and missing bias faults affect only the intended record.

All 24 catalog row and LTO combinations match the native packet field-by-field, including metadata version, kernarg size and alignment, wave size and workgroup size. Every catalog selection, named request and repeated generation also produces identical assembly, object and linked-image bytes for that row and LTO setting. Each image matched 31,270 CPU GEMM outputs and left 87,722 padding slots intact across the two routes. The 24 comparisons cover 12 distinct linked LLVM images, all different from the earlier 16×16 A-M/B-N images. At each depth and precision the two native width variants map to the same generated image in one LTO build.

All 12 original images needed 32 bytes of readable A/B allocation slack on either side of the operands in the CPU bounds checker. The LLVM candidates passed with ordinary allocations. Both LTO builds reject all 12 compact-packet requests before writing assembly. The CPU replays compare results and launch behavior. No GPU timing has been collected.

| DepthU | LDS bytes, native / LLVM | Vector register metadata, native / LLVM |
| --- | --- | --- |
| 32 | 7,680 / 7,552 | 44–47 / 96 |
| 64 | 15,360 / 15,104 | 52–63 / 160–164 |
| 128 | 30,720 / 30,208 | 99–121 / 287–301 |

DepthU128 LLVM includes the accumulator bank in the reported vector register total and uses no private scratch memory in either build. These resource counts are available for selecting device measurements. [Per-row hashes, counts and resources](gfx942-k1-am-bn-32x16.tsv)


Both LTO builds add exactly 12 entries in the 16,659-row, 22-file gfx942 grouped census, growing the accepted set from 127 to 139. All 254 earlier catalog assembly comparisons and 20 named K0 and K1 controls are byte-identical. All 36 admitted A-M/B-N row projections pass the focused catalog test in both builds, including deliberate schema mutations. The old 16×16 replay commands retain their exact output. The gfx942 grouped catalog and linked kernel checks pass in both builds. [Prior catalog assembly comparisons](gfx942-k1-am-bn-32x16-prior-assembly.tsv) [Named control comparisons](gfx942-k1-am-bn-32x16-named-controls.tsv)

## Remaining source scope

This brings the proven A-M/B-N source scope to 36 of 66 rows across both C/D formats.

| Macro tile | Admitted rows | Rows still screened | Workgroup and wave group | Remaining row IDs per C/D format at DepthU32 / 64 / 128 |
| --- | ---: | ---: | --- | --- |
| 16×16 | 24 | 0 | [16,4,1], [1,1] | |
| 32×16 | 12 | 0 | [32,4,1], [2,1] | |
| 64×16 | 0 | 12 | [64,4,1], [4,1] | 6,7 / 38,39 / 67,68 |
| 16×64 | 0 | 12 | [16,16,1], [1,4] | 12,13 / 44,45 / 71,72 |
| 32×32 | 0 | 6 | [32,8,1], [2,2] | 8 / 40 / 69 |

The 30 remaining rows need their own native launch and correctness comparisons. Those shapes all use four 64-lane waves per workgroup. Their separate K/N requests already exercise the MFMA16 geometry. The mixed A-M/B-N route still needs tests for lane mapping, LDS capacity and the full typed packet across both C/D formats. [Source rows and scope](gfx942-k1-am-bn-scope.tsv)

## Reproduce HHS DepthU128 row 65

Set `GENERATOR` to either LTO build and `CATALOG` to the pinned HHS YAML.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 65
"$GENERATOR" --emit-config k1-32x16-mfma16-hhs-a-m-b-n --target gfx942 \
  --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-am-bn f16 128 32x16
```
