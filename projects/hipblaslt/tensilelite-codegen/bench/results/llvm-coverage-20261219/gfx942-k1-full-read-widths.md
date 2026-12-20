# Admit full gfx942 grouped K1 B-width siblings

Fourteen more source rows select existing scalar LLVM kernels. Each row matches its own original writer's launch ABI and CPU output in both LTO builds. This is the largest group in the census that reuses a previously admitted tile, reduction depth, layout and packet.

## Source pairs

The seven rows appear in both `aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` catalogs under `aquavanjaram/gfx942/FreeSize` at ROCm Libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Both use FP16 A/B, FP32 accumulation, A contiguous along K and B along N. HSS stores FP32 C/D and HHS stores FP16 C/D. The full epilogue includes the existing D bias, scale vector and activation controls.

| Tile | DepthU | Previously admitted row | New row | A read width | Writer B read width before → after |
| --- | ---: | ---: | ---: | ---: | ---: |
| 64×16 | 32 | 4 | 5 | 4 | 2 → 1 |
| 16×16 | 64 | 27 | 28 | 8 | 8 → 1 |
| 32×16 | 64 | 29 | 30 | 8 | 8 → 1 |
| 64×16 | 64 | 31 | 32 | 8 | 4 → 1 |
| 16×16 | 128 | 51 | 52 | 8 | 8 → 1 |
| 32×16 | 128 | 53 | 54 | 8 | 8 → 1 |
| 64×16 | 128 | 55 | 56 | 8 | 8 → 1 |

The source pairs agree on every screened field except the writer's B read width. They retain scalar output, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, source swap off and no stagger. The selector accepts B width 1 with the matching A width and these existing N=16 shapes. The 32×32 and 16×64 profiles keep their earlier B width requirements.

## Proof

Build the writer from `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Both standalone LTO builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Original and LLVM images have 29 launch fields in the same 144-byte v3 packet with 124-byte packed and 196-byte external records.

The pinned native and generated images pass both CPU launch routes using ordinary allocations. Each replay checks tile edges and K tails, mixed epilogues, a seven-workgroup prefix, invalid A addresses, and missing bias. The 28 generated images match 2,498,000 CPU GEMM outputs and preserve 4,720,456 padding slots. For each LTO build, selected YAML, named and repeated requests agree on assembly, ELF object and linked image. The assembly also matches the earlier named profile byte for byte.

Both builds admit exactly 14 additional source rows and preserve all 176 prior assembly results from the 16,659-row census. The focused gfx942 kernel and catalog checks passed in both builds. With the compact sibling patch, this raises the accepted catalog count from 76 to 102. Both selector patches reuse existing LLVM programs. GPU correctness and timing remain open. [Source row pairs](full-source-width-scope.tsv) · [Linked and CPU evidence](gfx942-k1-full-read-widths.tsv)

## Reproduce row 56

Set `GENERATOR` to either LTO build and `CATALOG` to the pinned full HHS source.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 56
"$GENERATOR" --emit-config k1-64x16-mfma16 --target gfx942 \
  --output named.s --depth-u 128 --cd-format f16
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --k1-operand-layout gfx942 default 64x16 f16 f16
```
