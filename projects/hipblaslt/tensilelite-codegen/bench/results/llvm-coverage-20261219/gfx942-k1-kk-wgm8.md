# Three gfx942 grouped K/K kernels use the existing WGM8 implementation

Rows 2084, 2182 and 2266 select the LLVM full-packet K/K kernels already used for their tile and element types. The three exact aliases bring the admitted grouped catalog from 342 to 345 and add no lowering or new LLVM binary variant. The native originals and both LTO builds pass the same packed and external CPU launches with the actual WGM8, zero-stagger host words.

| Native HHS row | UID | Tile | Full-grid and prefix D values checked per LTO build |
| --- | --- | --- | ---: |
| 2084 | `0uR2vquXzjYw` | 16×64 | 61,340 |
| 2182 | `0uR2vquTa248` | 32×32 | 60,348 |
| 2266 | `0uR2vquS5kJg` | 32×16 | 30,844 |

The source is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` from `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. These are FP16 A, B, C and D with FP32 accumulation, wave64 MFMA16, DepthU128, prefetch 2, 8/8 native read widths, scalar writes, GSU1 and LocalSplitU1. They have `SourceSwap=true`, raw `MultipleBuffer`, `MIArchVgpr=false`, non-temporal inputs 0/0, WGM8, XCC1 and zero stagger. The selector checks the exact row UID, typed full launch and the shared K/K alias fields. Scheduled rows require the supported v3 custom WGM, custom stagger, user GSU and universal launch settings. BF16 rows stay outside this scope.

## What the host writes

The pinned writer `72b46468583fbf282b8b207e756133547aefc3ad` normalizes the raw `StaggerUMapping: 1` to 0 because `StaggerU` is zero. `SizeMapping.FromOriginalState` carries that normalized map and shift 0 into the serialized host mapping. In `ContractionSolution.cpp`, the launch derives these two words for the MI300X fixture with 304 compute units and default runtime overrides.

| Packet field | Byte offset | Value | Decoded input |
| --- | ---: | --- | --- |
| `internalArg0` | 4 | `0x00000001` | GSU 1, stagger count 0, shift 0, stagger map 0 |
| `internalArg1` | 8 | `0x4c010008` | WGM 8 in bits 0–15, XCC 1 in bits 16–21, CU-group size 304 in bits 22–31 |

The source uses `WorkGroupMappingXCCGroup: -1`. With XCC1, the host replaces that value with the device CU count. The prefix fixture keeps the entire word, including the CU count. Every image uses the 29-field, 144-byte v3 segment with 124-byte packed records or 196-byte external records. [Normalized writer and host values](gfx942-k1-kk-wgm8-normalized-support.json)

## CPU proof

The native images were captured from the pinned writer with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Their complete v3 argument metadata and workgroup sizes match the prior LLVM linked images. Both LTO builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Each route runs three asymmetric GEMMs with different strides, alpha/beta, scale, bias and activation. The first output grid is 3×10 tiles to exercise the full eight-column stripe and two-column remainder. Other records exercise a long K=387 reduction, K tails and two batches. A seven-workgroup prefix keeps the full launch's packet but uses only physical workgroups 0 through 6, then verifies the seven mapped tiles and checks that all other D slots remain untouched. A shifted A address is detected in the second record only. Across both routes and every row, each LTO build matches 152,532 expected D values and preserves 120,980 padding or inactive slots using ordinary allocation bounds. [Native replay and binary hashes](gfx942-k1-kk-wgm8-native.tsv) · [Scratch replay delta](../../gfx1250-gemm-rocjitsu.cpp)

Both LTO builds select exactly these three additional rows across 16,659 solutions in 22 pinned files. Every other inspector record is identical. Each of the six new row/LTO pairs emits the exact existing assembly, repeats byte for byte and rejects the compact packet. All 684 prior assembly hashes match. The focused fixtures also reject altered WGM, stagger, host capability or ABI version. Physical GPU correctness and timing are pending. [New assembly receipts](gfx942-k1-kk-wgm8-new-assembly.tsv) · [Previous assembly receipts](gfx942-k1-kk-wgm8-prior-assembly.tsv)

## Reproduce row 2084

Set `GENERATOR` to either LTO build and `PINNED_HHS` to the pinned HHS catalog. The scratch `capture.sh rest`, `normalized-support.sh` and `check-native-exact.py` reconstruct the native references and verify both routes. Use the `--gfx942-k1-k-k-wgm8 16x64` scratch replay mode for row 2084.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 2084
"$GENERATOR" --emit-config k1-16x64-mfma16-hhs-k-k --target gfx942 \
  --output named.s --depth-u 128
cmp selected.s named.s
```
