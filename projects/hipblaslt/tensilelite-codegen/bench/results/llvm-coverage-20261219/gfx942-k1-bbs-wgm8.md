# Three gfx942 BF16 K/K rows with WGM8 and zero stagger

The three pinned source rows match the native launch ABI and CPU results on both grouped routes. Rows 1640 and 1822 select linked LLVM kernels already used for their shapes. Row 1738 adds a 32×32 DepthU128 configuration of the same BF16 builder. The existing LLVM launch mapping, LDS staging, MFMA and output code handle all three.

| Native BBS row | UID | Tile | D values checked per LTO build | LLVM LDS bytes |
| --- | --- | --- | ---: | ---: |
| 1640 | `0uR2vqh4IGXE` | 16×64 | 61,340 | 57,600 |
| 1738 | `0uR2vqh0ai96` | 32×32 | 60,348 | 51,712 |
| 1822 | `0uR2vqgwtPZl` | 32×16 | 30,844 | 30,208 |

## Source and host packet

The input is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Rows use BF16 A/B/C/D, FP32 accumulation, A and B contiguous along K, FP32/BF16 D bias, alpha-vector scaling and activation. They share wave64 MFMA16, DepthU128, prefetch 2, native read widths 8/8, scalar stores, GSU1, LocalSplitU1, raw `MultipleBuffer`, `SourceSwap=true`, `MIArchVgpr=false`, and `NonTemporalA/B=0/0`. The exact source-row selector uses those fields, the full v3 packet, and the shared WGM8 capability and zero-stagger checks.

The pinned writer normalizes raw `StaggerUMapping: 1` to 0. `SizeMapping.FromOriginalState` carries the cleared stagger map and shift into the host. For the MI300X fixture with 304 compute units, `ContractionSolution.cpp` packs `internalArg0=0x00000001` at byte 4 and `internalArg1=0x4c010008` at byte 8. The first word encodes one split and zero stagger. The second encodes WGM8, XCC1 and the configured CU-group size of 304. Full-grid and prefix runs both keep those words. The v3 packet has 29 fields in 144 bytes, 124-byte packed records and 196-byte external records. [Normalized fields and host words](gfx942-k1-bbs-wgm8-normalized-support.json)

## CPU evidence

Native captures from writer `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417` match the LLVM launch metadata in both LTO builds. The toolchain uses host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

The bounds-checked replay uses three asymmetric records, mixed FP32 and BF16 bias, scaling and activation, distinct A/B strides, K tails and batches. The first record has a 3×10 tile grid, which crosses the WGM8 stripe boundary. The seven-workgroup prefix verifies the expected mapped tiles and leaves the other D slots untouched. Shifted A and missing bias fail only the second record in each route. The CPU fixture checks 152,532 D values and 120,980 untouched slots per LTO build. Generated GSU2 launches leave D and the argument records intact, and the access observer reports zero issued data accesses. Each generated assembly, object and HSACO repeats byte for byte. [Native and LLVM replay hashes](gfx942-k1-bbs-wgm8-proof.tsv) ·

The grouped catalog advances from 361 to 364 in both LTO modes. Across 16,659 entries in 22 files every other inspector result is identical. All 722 previous row/LTO assemblies retain their exact hashes. Six new row/LTO selections match their verified shared-builder images, repeat byte for byte and reject compact ABI. Eleven focused BF16 fixtures per mode verify the existing and added source contracts. All 100 screened K/K rows now have CPU evidence. Physical GPU correctness and timing are pending. [New assembly receipts](gfx942-k1-bbs-wgm8-new-assembly.tsv) · [Previous assembly receipts](gfx942-k1-kn-source-swap-prior-assembly.tsv) · [K/K scope](gfx942-k1-bbs-wgm8-scope.tsv)

## Reproduce row 1738

Set `GENERATOR` to either LTO build and `PINNED_BBS` to the cited YAML. The scratch `capture.sh rest`, `normalized-support.sh` and `prove-native.py` reconstruct and replay the originals. Use `--gfx942-k1-bbs-wgm8 32x32` for the raw replay.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_BBS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 1738
"$GENERATOR" --emit-config k1-32x32-mfma16-bbs --target gfx942 --output named.s
cmp selected.s named.s
```
