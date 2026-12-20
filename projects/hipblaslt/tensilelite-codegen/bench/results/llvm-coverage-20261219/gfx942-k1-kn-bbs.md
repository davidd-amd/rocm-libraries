# Thirteen gfx942 grouped BF16 K/N rows

Thirteen pinned source rows select four typed K/N configurations of the existing BF16 LLVM grouped builder. Changing the B axis to N reuses the launch, operand staging, MFMA and output code. The new profiles preserve the full BF16 packet and its FP32 accumulation and mixed-bias support.

| Tile | DepthU | Source rows | Named profile |
| --- | ---: | --- | --- |
| 32×16 | 128 | 7, 8, 29 | `k1-32x16-mfma16-bbs-k-n` |
| 32×32 | 128 | 305, 306 | `k1-32x32-mfma16-bbs-k-n` |
| 64×16 | 64 | 20 | `k1-64x16-mfma16-bbs-k-n-depth64` |
| 64×16 | 128 | 11, 12, 15, 30, 33, 34, 38 | `k1-64x16-mfma16-bbs-k-n` |

## Source and launch contract

The pinned file is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A and B use BF16, with A contiguous along K and B along N. C and D are BF16. The MFMA accumulates in FP32. The full epilogue uses beta, alpha-vector scaling, activation and D bias with selectors 0 for FP32 and 7 for BF16. A, B, D and C are BF16 pointers at offsets 32, 40, 72 and 80. The v3 kernel argument segment contains 29 fields in 144 bytes. Packed records are 124 bytes, and external records are 196 bytes.

The exact source entries require wave64 MFMA16, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger, scalar stores, their recorded A/B read widths, `SourceSwap=true`, `MIArchVgpr=true` and raw `MultipleBuffer`. Ten rows use `NonTemporalA=4`, the other three use 0, and all use `NonTemporalB=0`. The GSU1 host path writes directly to D. The MI300X fixture with 304 CUs passes `0x00000001` and `0x4c010001` on both routes. The selector also checks both operand axes when choosing the configuration. [Exact source scope](gfx942-k1-kn-bbs-scope.tsv) · [Normalized host data](gfx942-k1-kn-bbs-normalized-support.json)

## CPU proof

The pinned native writer is `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Both LLVM builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. All thirteen linked originals match the LLVM argument metadata, kernel argument segment size and alignment, wave size, and required workgroup size using both device LTO settings.

Both routes match an independent CPU GEMM oracle with ordinary allocations. The fixtures exercise different strides, batched edges, K tails, K=0, zero alpha, activation, scaling, both bias formats and a seven-workgroup prefix. Shifted A and missing bias affect only the intended record. Each LTO build checks 652,654 D values and 1,119,010 untouched slots over 13 sources. All four generated configurations repeat identical assembly, object and linked bytes. The GSU2 control leaves D and argument records intact and issues zero data accesses. [Native and LLVM proof hashes](gfx942-k1-kn-bbs-proof.tsv)

The catalog grows from 415 to 428 in both builds. All other inspector records across 16,659 rows and 22 pinned files are identical. All 830 earlier row/LTO assemblies match their exact hashes. The 26 new row/LTO selections match the proved K/N assembly, repeat byte for byte and reject compact ABI. Sixteen focused fixtures per build also check BF16 metadata, invalid axis or tuning changes, and refusal of named K/N requests changed to B-K, FP16 C/D or prefetch 1. Physical GPU correctness and timing are pending. [New assembly hashes](gfx942-k1-kn-bbs-new-assembly.tsv) · [Prior assembly hashes](gfx942-k1-kn-bbs-prior-assembly.tsv) · [K/N and K/K assembly hashes](gfx942-k1-kn-bbs-layout-assembly.tsv)

## Reproduce row 20

Use either LTO build and set `PINNED_BBS` to the file above. The commands compare the catalog selection and the named generator request.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_BBS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 20
"$GENERATOR" --emit-config k1-64x16-mfma16-bbs-k-n-depth64 --target gfx942 --output named.s
cmp selected.s named.s
```
