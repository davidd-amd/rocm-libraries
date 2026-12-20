# gfx942 grouped A-M/B-N at DepthU64 and DepthU128

Sixteen more pinned rows use the existing 16×16 A-M/B-N requests with a longer reduction block. The two C/D formats retain their typed launch packets and reuse the shared MFMA16, LDS, routing and output builders.

## Native source rows

The rows are in `aquavanjaram_Cijk_Ailk_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` under `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Each has a 16×16 tile, 64 workitems, wave64, PGR2, GSU1, LocalSplitU1, WGM1/XCC1 and the full D bias, scale and activation epilogue. HSS uses FP32 C/D. HHS uses FP16 C/D. Both use FP16 A/B and FP32 accumulation, with A contiguous along M and B along N.

| DepthU | Rows in each catalog | A/B read widths in order |
| --- | --- | --- |
| 64 | 32, 33, 34, 35 | 8/8, 1/8, 8/1, 1/1 |
| 128 | 61, 62, 63, 64 | 8/8, 1/8, 8/1, 1/1 |

The catalog selector checks the source index, UID, precision, depth, wave geometry, read widths and full schedule for each row. Both named requests use the existing `--depth-u` option. The launch uses the 29-field, 144-byte v3 packet, with 124-byte packed and 196-byte external records.

## Proof

Generate the native writer images using writer commit `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Build the standalone generator in both device LTO modes with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

The CPU fixture exercises both launch routes, full FP32 and FP16 bias, scaling, activation, K=0, α=0, tile edges, batches, odd strides, and K values around one and two reduction blocks. It checks D bytes, padding and both guard regions, unchanged argument records, a seven-workgroup prefix, a shifted A pointer and a missing bias. Eight original writer images with A read width 8 use the simulator's 32-byte A/B allocation slack on each side. The eight original A-width-1 images use ordinary allocations.

All 29 launch metadata fields match the native image for each row. The named, selected and repeated requests agree on assembly, ELF object and linked bytes within each LTO build. Across 32 LLVM row/LTO replays, ordinary allocations pass with 587,968 D values and 2,871,616 preserved padding slots.

The 16 source rows yield four new programs, one per depth and C/D format. The four width pairs are aliases of that program within each LTO build. The eight LTO-specific linked hashes are distinct from one another and from the four earlier DepthU32 linked hashes. [Linked and replay receipts](gfx942-k1-am-bn-depth64-128.tsv)

| DepthU | Native LDS bytes | LLVM LDS bytes | Native VGPR metadata | LLVM VGPR metadata, LTO off / on |
| --- | ---: | ---: | ---: | ---: |
| 64 | 13,312 | 12,928 | 57–79 | 200 / 172 |
| 128 | 26,624 | 25,856 | 109–229 | 359–368 / 296–303 |

All images report zero fixed private bytes. Physical GPU correctness and performance remain open.

The earlier DepthU32 CPU invocation and its optional `writer-slack` form produce identical results with the extended runner.

Both LTO builds add exactly 16 entries in the 16,659-row census, growing the accepted set from 111 to 127. All 222 earlier row/LTO assembly comparisons and 12 named controls remain byte-identical. The controls include the earlier DepthU32 A-M/B-N requests plus K0, 16×16 and existing grouped kernels. Eight representative attempts to use the compact packet wrote no assembly. The gfx942 grouped catalog and linked kernel checks pass in both builds. [Pinned layouts and source scope](gfx942-k1-am-bn-scope.tsv)

## Remaining rows

This completes the 24 screened 16×16 rows across DepthU32, 64 and 128. The other 42 screened A-M/B-N rows need their own native comparisons.

| Macro tile | Remaining rows across the three depths |
| --- | ---: |
| 32×16 | 12 |
| 64×16 | 12 |
| 16×64 | 12 |
| 32×32 | 6 |

## Reproduce HHS DepthU128 row 61

Set `GENERATOR` to either LTO build and `CATALOG` to the pinned HHS catalog.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 61
"$GENERATOR" --emit-config k1-16x16-mfma16-hhs-a-m-b-n --target gfx942 \
  --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-am-bn f16 128
```
