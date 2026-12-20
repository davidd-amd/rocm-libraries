# Thirty-eight gfx942 grouped K/N aliases reuse existing LLVM kernels

The 19 HSS and 19 HHS rows reuse 24 existing LLVM kernels per LTO build. Each pinned native original matches the launch ABI and CPU outputs for packed and external records. The selector uses the existing K/N request for the matching tile, reduction depth and C/D type, so no new LLVM program is needed.

| Macro tile | DepthU32 rows per precision | DepthU64 rows per precision | DepthU128 rows per precision |
| --- | --- | --- | --- |
| 16×16 | — | 237, 238 | 391, 392 |
| 32×16 | — | 239, 240 | 393, 394 |
| 32×32 | — | 249 | 401 |
| 64×16 | 71, 72 | 241, 242 | 395, 396 |
| 16×64 | 93 | 263 | 409 |

## Source and host contract

The two pinned inputs are `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` from `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A and B use FP16 with A contiguous along K and B along N. They accumulate in FP32. HSS uses FP32 C/D, and HHS uses FP16 C/D. The full grouped epilogue includes D bias, alpha-vector scaling and activation. The packet uses 29 fields in 144 bytes, 124-byte packed records and 196-byte external records.

The rows share wave64 MFMA16, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger, scalar output, and `SourceSwap=true`. For these exact source UIDs the selector checks the native A/B read widths, `MIArchVgpr=false`, zero non-temporal flags, fused activation settings and the absent raw `_GlobalAccumulation` field. The pinned writer normalizes the raw source to `MultipleBuffer`, and the host uses direct grouped output at GSU1. It writes `0x00000001` and `0x4c010001` for the default MI300X fixture with 304 CUs. [Exact source row IDs and widths](gfx942-k1-kn-source-swap-scope.tsv) · [Normalized host fields](gfx942-k1-kn-source-swap-normalized-support.json)

The K/N screen includes 3,442 rows in five pinned FreeSize and GridBased files, with 60 accepted before this slice. All five files use full epilogues. The 13 HHS rows with explicitly configured raw `MultipleBuffer` and the 13 BF16 candidates of the same geometry remain separate cases. The BF16 candidates require K/N configurations for the BF16 full-packet builder.

## CPU verification

All 38 native images were generated from writer `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Each original matches the frozen C++ LLVM profile's entire v3 launch metadata, including argument names, types and offsets, segment size and alignment, wave size and workgroup size. The generated profiles use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Both routes match an independent CPU GEMM oracle across asymmetric dimensions and strides, K tails, zero alpha, padding, mixed bias, scaling and activation. The seven-workgroup prefix checks selected outputs. Shifted A and missing bias are detected in the affected record only. Each LTO mode matches 1,636,708 D values and preserves 3,367,036 padding or inactive slots across the 38 rows. Every original and LLVM replay passes with ordinary memory allocations. [Native and both LTO proof hashes](gfx942-k1-kn-source-swap-proof.tsv) ·

Both LTO builds change the catalog count from 364 to 402. Across 16,659 entries in 22 pinned files every other inspection record is identical. All 728 historical row/LTO assemblies retain their exact hashes. The 76 added row/LTO selections match the previously emitted named kernels, repeat byte for byte and reject the compact ABI. Twelve focused fixtures per LTO mode verify source selectors, argument metadata and rejected mutations. Physical GPU correctness and timing are pending. [New assembly hashes](gfx942-k1-kn-source-swap-new-assembly.tsv) · [Historical assembly hashes](gfx942-k1-kn-source-swap-prior-assembly.tsv) · [Remaining screened rows](gfx942-k1-kn-next-candidates.tsv)

## Reproduce HHS row 393

Set `GENERATOR` to either LTO build and `PINNED_HHS` to the HHS source above. Use `capture.sh rest`, `normalized-support.sh`, `freeze-existing.py` and `prove-kn.py` in the scratch directory to reproduce the native comparison. The scratch CPU runner mode for this row is `--gfx942-k1-k-n f16 128 32x16`.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 393
"$GENERATOR" --emit-config k1-32x16-mfma16 --target gfx942 \
  --output named.s --depth-u 128 --cd-format f16
cmp selected.s named.s
```
