# Deep and multiwave gfx942 grouped A-M/B-K

This patch extends the proven four-row A-M/B-K cohort to the rest of the screened source rows with SourceSwap=false. It uses the same grouped launcher, MFMA16 reduction, output builder and full typed launch packet. It adds typed 32×16, 64×16, 32×32 and 16×64 app profiles and enables the existing DepthU64 and 128 builders for A-M/B-K. The original 16×16 DepthU32 options keep their names and configuration.

## Source scope

The two sources are `aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. All rows use FP16 A/B, FP32 accumulators, wave64, 16×16×16 MFMA, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, no stagger and scalar output. HSS and HHS select FP32 or FP16 C/D respectively.

| Tile | Required wave group | Row indices per C/D format at DepthU32 / 64 / 128 | Added rows |
| --- | --- | --- | ---: |
| 16×16 | [1,1] | already admitted 0,1 / 33,34 / 66,67 | 8 |
| 32×16 | [2,1] | 2 / 35 / 68 | 6 |
| 64×16 | [4,1] | 3 / 36 / 69 | 6 |
| 32×32 | [2,2] | 4 / 37 / 70 | 6 |
| 16×64 | [1,4] | 7,8 / 40,41 / 72,73 | 12 |

The app matches each pinned UID, workgroup geometry, read widths, operand axes, C/D type and v3 schedule. Fifty-one screened rows use SourceSwap=true and three differ in launch geometry. Their catalog admission stays closed. [Exact row scope](gfx942-a-m-b-k-scoped.tsv)

## Proof

The original writer commit is `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The LLVM proof uses the existing Clang 20.1.2 and ROCm 7.2.4 SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e` archives with three affected C++ translation units rebuilt in each device LTO mode.

The CPU harness checks the original and generated images on both routes of the 29-field, 144-byte v3 launch and its 124-byte packed and 196-byte external records. It covers edges, odd strides, batches, zero K and alpha, tails around one and two reduction blocks, mixed D bias, scale vector and activation, unchanged launch records, D padding and guard bytes, and deliberate shifted-A and missing-bias faults.

Rows 34, 70 and 73 were checked in each C/D format first. They exercise 16×16 DepthU64, 32×32 DepthU128 and 16×64 DepthU128. Both native row 70 runs need 32 bytes of readable A/B allocation slack on either side in the CPU bounds checker. The four other originals and every generated representative pass ordinary bounds. [Representative receipts](gfx942-k1-am-bk-representative.tsv)

## Cohort results

All 38 added rows passed CPU replay and native ABI checks with LTO on and off. Each row and build emitted identical assembly, object and linked image bytes through its selected catalog row, its typed request and a second run. All generated images passed ordinary allocation bounds.

| Tile | Added source rows | Original rows needing 32-byte readable A/B allocation slack | D values checked across both builds | D padding slots preserved across both builds |
| --- | ---: | ---: | ---: | ---: |
| 16x16 | 8 | 4 | 293,984 | 1,435,808 |
| 32x16 | 6 | 6 | 375,240 | 1,052,664 |
| 64x16 | 6 | 6 | 666,696 | 1,022,328 |
| 32x32 | 6 | 4 | 686,280 | 1,045,752 |
| 16x64 | 12 | 2 | 1,376,400 | 2,305,776 |

The added rows produce 28 distinct program configurations per LTO build. Including the first four rows, the verified 42 source rows cover 30 configurations per LTO build and 60 distinct linked images across the two modes. Alternate native read-width choices share generated images when their typed shape, reduction depth and C/D type match. The maximum generated LDS allocation is 57,600 bytes and every generated image reports zero fixed private bytes. GPU correctness and timing are pending. [Linked and numerical receipts](gfx942-k1-am-bk-deep.tsv) [All screened rows and their status](gfx942-a-m-b-k-verified.tsv)

The 16,659-row census has exactly 38 additional acceptances in each build, increasing the grouped total from 173 to 211. Earlier accepted source rows and all 64 previously verified A-M/B-N and A-M/B-K assembly hashes are unchanged. The 42 focused fixtures pass in both modes, including source guards. All 76 attempts to select the compact ABI for the added full rows are rejected before writing output.

## Reproduce HHS row 73

Set `GENERATOR` to an LTO off or on build, `CATALOG` to the pinned HHS source and `ROCJITSU_RUNNER` to the grouped replay runner.

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 73
"$GENERATOR" --emit-config k1-16x64-mfma16-hhs-a-m-b-k --target gfx942 \
  --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-am-bk f16 128 16x64
```
