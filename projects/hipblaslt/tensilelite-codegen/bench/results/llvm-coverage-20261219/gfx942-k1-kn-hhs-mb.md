# Thirteen gfx942 K/N HHS MultipleBuffer aliases

Thirteen pinned HHS source rows reuse four LLVM K/N kernels per LTO build. Each row keeps the full grouped launch packet and direct FP16 output at GSU1. The patch adds exact source aliases and tests. It reuses the existing named configurations and shared generation code.

| Tile | DepthU | Source rows |
| --- | ---: | --- |
| 32×16 | 128 | 451, 452, 473 |
| 32×32 | 128 | 749, 750 |
| 64×16 | 64 | 464 |
| 64×16 | 128 | 455, 456, 459, 474, 477, 478, 482 |

## Source and launch contract

The pinned catalog is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HHS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A, B, C and D use FP16. A is contiguous along K and B along N. MFMA accumulates in FP32. The full epilogue supports beta, D bias, alpha-vector scaling and activation. The v3 launch has 29 fields in 144 bytes and uses 124-byte packed records or 196-byte external records.

Each exact UID requires its recorded A/B read widths, wave64 MFMA16, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger and scalar stores. The raw schedule sets `MultipleBuffer`, `SourceSwap=true`, and `MIArchVgpr=true`. Ten rows use `NonTemporalA=4` and three use `NonTemporalA=0`. All use `NonTemporalB=0`. At GSU1, the pinned grouped host path writes directly to D on both routes. The MI300X fixture with 304 CUs uses `internalArg0=0x00000001` and `internalArg1=0x4c010001`. The separate BF16 cases remain outside this patch. [Exact UIDs and source fields](gfx942-k1-kn-hhs-mb-scope.tsv) · [Normalized host values](gfx942-k1-kn-hhs-mb-normalized-support.json)

## Verification

Native captures from writer `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` match the four frozen LLVM profiles in both LTO builds. The ABI comparison covers every argument name, type, size and offset, argument alignment, wavefront size and workgroup size. LLVM uses host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Packed and external CPU replays use asymmetric shapes and strides, batched edges, K tails, zero alpha, D bias and activation. A seven-workgroup prefix checks exact output ownership. A shifted A address or lost bias fails only its own record. Both LTO builds and all 13 actual originals pass under ordinary allocation bounds. Each mode matches 652,654 D values and preserves 1,119,010 untouched slots. [Proof and code-object hashes](gfx942-k1-kn-hhs-mb-proof.tsv)

The focused selector fixtures require the raw `MultipleBuffer` field. They reject its absence, the single-kernel variant, GSU2, changed swap or register flags, altered A/B read widths, changed non-temporal values, and modified operand layout or UID. Both LTO builds increase the accepted catalog count from 402 to 415. All other inspector records across 16,659 source rows and 22 pinned files match the previous version. All 804 prior row/LTO assembly hashes are identical. The 26 added selections match the existing named assembly, repeat byte for byte and refuse the compact ABI. Physical GPU correctness and timing are pending. [New assembly hashes](gfx942-k1-kn-hhs-mb-new-assembly.tsv) · [Prior assembly hashes](gfx942-k1-kn-bbs-prior-assembly.tsv)

## Reproduce HHS row 464

Use either LTO build and the pinned HHS YAML. The commands compare the catalog selection and the named generator request.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 464
"$GENERATOR" --emit-config k1-64x16-mfma16 --target gfx942 \
  --output named.s --depth-u 64 --cd-format f16
cmp selected.s named.s
```
