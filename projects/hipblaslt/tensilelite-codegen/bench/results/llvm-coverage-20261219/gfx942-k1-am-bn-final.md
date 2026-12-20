# Remaining gfx942 grouped A-M/B-N source rows

Both shapes use the existing grouped MFMA16 generator with A contiguous along M, B contiguous along N and the full bias, scale and activation epilogue. Two typed app requests per shape select FP32 or FP16 C/D through the shared v3 packet builder. Matrix operands are FP16 and accumulators are FP32 in both cases.

## Exact source rows

The source files are `aquavanjaram_Cijk_Ailk_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` under `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Every row uses 256 workitems, wave64, PGR2, GSU1, LocalSplitU1, WGM1/XCC1 and scalar output. The selector checks each row's index, UID, shape, precision, depth and original A/B read widths.

| Tile | Native workgroup | MFMA wave group | Rows per C/D format at DepthU32 / 64 / 128 | Source rows |
| --- | --- | --- | --- | ---: |
| 16×64 | [16,16,1] | [1,4] | 12,13 / 44,45 / 71,72 | 12 |
| 32×32 | [32,8,1] | [2,2] | 8 / 40 / 69 | 6 |

The 16×64 A/B read-width variants are 2/8 and 1/8 at DepthU32, 4/8 and 1/8 at DepthU64, and 8/8 and 1/8 at DepthU128. The 32×32 row uses 4/4 at DepthU32 and 8/8 at the other two depths. Both reuse the layout-specific source width check introduced for 64×16.

## What the two shapes reuse

Both requests use the grouped MFMA16 main loop and the same launch-packet
validation, operand indexing and epilogue as the 32×16 and 64×16 shapes.
The app selects the tile geometry and C/D type. The CPU harness uses that
geometry to choose independent M/N edge cases and check every output row.

## Checks

The native writer is pinned at `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa at `507324fffa540b53e9e2d4da45ddce57742c5417`. Both standalone LLVM builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

The shared CPU replay exercises both routes of the 29-field, 144-byte version 3 launch packet, 124-byte packed records and 196-byte external records. It compares mixed FP32/FP16 D bias, alpha scaling and activation, K=0, alpha=0, M/N boundaries, batches, odd strides and K tails around one and two reduction blocks. It also checks D guards and padding, unchanged launch records, a seven-workgroup prefix and fault handling for a shifted A address and missing bias.

## Verified results

All 36 source row and LTO combinations match the native launch ABI and the packed and external CPU results. Each selection emits identical assembly, object and linked-image bytes when generated through its catalog row, through its named request and on a second run. The counted D values and padding slots are per image across both launch routes.

| Tile | Additional source rows | Distinct LLVM images per LTO build | D values | Padding slots | Native rows requiring 32-byte allocation slack |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16x64 | 12 | 6 | 57,350 | 96,074 | 2 |
| 32x32 | 6 | 6 | 57,190 | 87,146 | 4 |

All generated images passed with ordinary allocation bounds. The width choices within each 16×64 depth and precision reuse the same generated program. Each 32×32 depth and precision has one native source row. Across LTO modes, the 24 linked images differ from each other and from the 36 previously verified A-M/B-N images. The 66 pinned source rows therefore map to 30 configurations per LTO mode and 60 distinct LTO-specific images. [Per-row hashes and resources](gfx942-k1-am-bn-final.tsv) [All 66 verified rows](gfx942-k1-am-bn-verified-scope.tsv)

All 302 earlier row/LTO assembly comparisons and 56 named controls pass in each independent patch. In the 16,659-row census, 16×64 independently grows the admitted total from 151 to 163. The independent 32×32 case grows it from 151 to 157. The two admission sets are disjoint. Both patches together cover all 66 screened A-M/B-N rows among the 169 catalog rows expected to be admitted.

The previous generic shallow 32×32 A-free FP32 request emits the same assembly. Its FP16 variation changes only C and D value types in the new output metadata. The prior 16×64 generic request and deeper 32×32 generic requests enforce K/N. The new profiles encode the matching A-M/B-N shape and typed metadata using existing library generation.

| Tile | DepthU | Native LDS bytes | LLVM LDS bytes | Native VGPR metadata | LLVM VGPR metadata, LTO off / on |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16x64 | 32 | 13,824 | 14,464 | 44–47 | 84 / 88 |
| 16x64 | 64 | 27,648 | 28,800 | 50–55 | 140 / 140–144 |
| 16x64 | 128 | 55,296 | 57,600 | 94–105 | 260–262 / 260–266 |
| 32x32 | 32 | 12,800 | 12,928 | 44–47 | 76 / 80 |
| 32x32 | 64 | 25,600 | 25,856 | 47 | 124 / 128 |
| 32x32 | 128 | 51,200 | 51,712 | 89 | 220–228 / 220–224 |

All generated images report zero fixed private memory. These are CPU checks and static resource counts. Physical GPU correctness and timing are pending.

## Reproduce a selected HHS row

Set `GENERATOR` to either LTO build and `CATALOG` to the pinned HHS YAML. Use `TILE=16x64 ROW=71` or `TILE=32x32 ROW=69`. Both rows use DepthU128.

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index "$ROW"
"$GENERATOR" --emit-config "k1-${TILE}-mfma16-hhs-a-m-b-n" --target gfx942 \
  --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-am-bn f16 128 "$TILE"
```
