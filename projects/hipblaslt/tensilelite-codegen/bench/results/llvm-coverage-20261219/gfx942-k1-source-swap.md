# gfx942 grouped A-M/B-K source swap

Four pinned WGM1 rows reuse three existing LLVM configurations. The patch adds source-row aliases and checks each row's native accumulation setting. It adds no generated program. Both LTO builds pass the asymmetric CPU replay and the launch ABI checks.

## What changes in the original writer

For the pinned writer `72b46468583fbf282b8b207e756133547aefc3ad`, HSS row 1 emits MFMA with the A registers in source 0 and B registers in source 1. Its SourceSwap partner, HSS row 88, reverses those operands. The writer also changes the lane assignment for LDS reads and uses a separate accumulator-to-output coordinate mapping. The addresses passed to the kernel still identify the original A and B matrices. Their argument names, types and byte offsets all match the existing LLVM kernel.

The original assembly shows this directly in `v_mfma_f32_16x16x16_f16`. The writer's `LraTileAssignment` component computes the corresponding lane mapping. `ComputeStoreVgprsMFMASwap` maps the accumulator lanes to M/N output coordinates before the stores. LLVM's existing lowering chooses its own consistent operand and output layout.

## Source filter and exact scope

The source census uses the pinned `Ailk_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs` FreeSize files at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. It keeps FP16 A/B and FP32 accumulation, A contiguous along M and B contiguous along K, 16×16×16 MFMA, the five existing wave64 tile shapes, DepthU32/64/128, LocalSplitU1 and GSU1, PGR2, and scalar stores. The launch screen also compares wave geometry, identity XCC mapping, workgroup mapping, stream-K state and stagger.

| Candidate contract | Screened rows | New admissions |
| --- | ---: | ---: |
| Already verified with SourceSwap=false | 42 | 0 |
| SourceSwap=true, WGM1, raw accumulation absent | 42 | 2 |
| SourceSwap=true, WGM1, raw MultipleBuffer accumulation | 9 | 2 |
| SourceSwap=true, WGM8, StaggerU8 | 3 | 0 |

[Exact source rows and classes](gfx942-k1-source-swap-first-scope.tsv)

The two explicit MultipleBuffer representatives use the same 144-byte packet. The pinned host's packed and external grouped routes only enqueue a conversion kernel for GSU greater than one. These exact rows keep GSU1. The source selector still checks the raw field because it forms part of each row's pinned configuration.

## Representative CPU proof

The fixture uses different M/N sizes, A/B strides and matrix values. It checks mixed bias, scale and activation, batched edges, long tails, D padding, and unchanged argument records on both packed and external routes. Moving only the second record's A pointer is caught on both routes. All four original images and the matching LLVM images pass with ordinary allocation bounds on these fixtures.

| Original row | Tile, DepthU, C/D | Original LDS bytes | Why it is in the sample |
| --- | --- | ---: | --- |
| HSS 88 | 16×16, 32, FP32 | 6,464 | Standard swapped partner of prior HSS row 1 |
| HHS 414 | 32×32, 128, FP16 | 50,688 | FP16 output and four waves |
| HHS 586 | 32×32, 128, FP16 | 17,920 | MIArchVgpr and explicit MultipleBuffer |
| HHS 1806 | 16×64, 128, FP16 | 23,040 | MIArchVgpr, explicit MultipleBuffer and NonTemporalB=4 |

All eight catalog selections exactly match their previously generated LLVM assembly. Both builds pass the synthetic source checks and compact-packet rejection. Across the 16,659-row census the count rises from 211 to 215 and every earlier accepted record remains identical. [Selected assembly receipts](gfx942-k1-source-swap-admitted.tsv)

## Separate scheduling cases

Rows 1866, 1873 and 1879 have the existing 32×16, 16×16 and 32×32 wave geometry. The difference is WGM8 and runtime stagger with amount 8, stride 256 bytes and mapping mode 1. The pinned writer fills omitted host capabilities with v3, universal arguments and runtime stagger support. The native assembly reads stagger from the high 16 bits of internalArg0 and WGM from internalArg1. The MI300X defaults encode `0x20080001` and `0x4c010008` respectively, using 304 CUs.

The three originals match the corresponding generic LLVM launches with the exact host words and with a zero-stagger control. Both packed and external routes pass a WGM8 prefix as well as full-grid tests. The three fixtures check 15,836, 30,844 and 60,348 D values on 16×16, 32×16 and 32×32 respectively. Same-packet CPU replay demonstrates no need for a separate tile or reduction builder for these cases. Their source schedule is a separate small patch.

## Reproduce the asymmetric representative

Set `CATALOG` to the pinned HSS file, `GENERATOR` to either LTO build and `ROCJITSU_RUNNER` to the runner built with the . Use source row 88.

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index 88
"$GENERATOR" --emit-config k1-16x16-mfma16-a-m-b-k --target gfx942 --output existing.s
cmp selected.s existing.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj selected.s -o selected.o
"$LLVM_BIN/ld.lld" -shared --no-undefined selected.o -o selected.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' selected.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" selected.hsaco \
  "$symbol" --gfx942-k1-source-swap f32 32 16x16
```
