# Forty-seven gfx942 grouped K/K aliases reuse existing LLVM kernels

The pinned catalog accepts 342 grouped rows, up from 295. The 47 additional FP16-input K/K source rows reuse the existing 30 typed LLVM configurations per LTO build. The patch changes catalog selection and tests. It adds no new lowering or linked LLVM programs.

## Native source contracts

The selected rows are from `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. They use FP16 A/B with both contiguous along K, FP32 accumulation, and FP32 C/D for HSS or FP16 C/D for HHS. All use wave64 MFMA16, their pinned tile, reduction depth and A/B read widths, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger, and scalar writes. Both activation compilation settings, `ActivationFused` and `ActivationFuncCall`, are true. The selector checks the exact row index and UID and the effective register, memory and activation settings inherited from `DefaultSolution` or overridden by the row.

| SourceSwap | Raw `_GlobalAccumulation` | `MIArchVgpr` | `NonTemporalA/B` | Accepted rows |
| --- | --- | --- | --- | ---: |
| true | Absent | false | 0/0 | 30 |
| true | `MultipleBuffer` | true | 4/0 | 8 |
| true | `MultipleBuffer` | true | 0/0 | 5 |
| true | `MultipleBuffer` | true | 0/4 | 3 |
| false | `MultipleBuffer` | true | 0/0 | 1 |

In the native writer `SourceSwap` reverses MFMA operand order and changes the lane mapping between staging, accumulation and output. `MIArchVgpr` changes the register class used for MFMA accumulation. `NonTemporalA/B` specifies per-operand memory settings. The launch packet and memory layouts still match the corresponding typed K/K configuration. With compiled GSU1, the pinned host's `ContractionSolution.cpp` keeps both `solveGroupedGemm` and `solveGroupedGemmGPU` on the direct-output path. The native `MultipleBuffer` label is admitted for these exact single-split rows, and higher split counts remain rejected. The three HHS rows with other workgroup schedules and all BF16 follow-ons remain outside this patch. [Complete candidate scope](gfx942-k1-kk-alias-scope.tsv)

## Verification

All 47 native source rows were assembled and linked from writer `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. They yield 42 distinct native HSACO hashes. Each row's original had the same 29 argument definitions and 144-byte v3 launch metadata as the selected LLVM image, including alignment, wave size and workgroup size. Packed records are 124 bytes and external records are 196 bytes.

Both CPU routes matched on asymmetric dimensions, distinct A/B strides, mixed alpha/beta, bias, activation, scale and K tails. The comparison covered 370,136 D elements and 95,292 padding slots per LTO build. A shifted second A address failed only the affected record on each route. Every native and LLVM replay used ordinary allocation bounds. The LLVM files were the existing LTO-off and LTO-on images built with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. [Per-row ABI, replay and image hashes](gfx942-k1-kk-alias-native.tsv)

The focused selector test uses six representatives covering both C/D types and all five native contracts. Changing the UID, swap, accumulation, register, per-operand memory setting or activation setting makes the selector refuse the row. Across 16,659 rows in 22 files, exactly 47 previously rejected rows become accepted in each build. Every other inspector record is identical. The 94 new row/LTO pairs match the existing named LLVM assembly, re-emit identical bytes and refuse the compact launch ABI. Every one of the previous 590 row/LTO pairs retains its exact assembly hash. Physical GPU correctness and timing are pending. [New assembly hashes](gfx942-k1-kk-alias-new-assembly.tsv) · [Previous assembly hashes](gfx942-k1-kk-wgm8-prior-assembly.tsv)

## Reproduce HHS row 1626

Set `GENERATOR` to either LTO build and `PINNED_HHS` to the pinned HHS catalog path above. The scratch commands `capture.sh rest` and `check-native.py` reconstruct and replay all native images. `verify-focused.py` and `verify-catalog.py` verify the updated production selector.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 1626
"$GENERATOR" --emit-config k1-16x64-mfma16-hhs-k-k --target gfx942 \
  --output named.s --depth-u 128
cmp selected.s named.s
```
