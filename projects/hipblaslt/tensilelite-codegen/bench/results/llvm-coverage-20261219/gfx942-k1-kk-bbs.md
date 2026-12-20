# Sixteen gfx942 grouped BF16 K/K catalog rows

Sixteen pinned BBS rows select seven configurations of the existing LLVM grouped GEMM builder. Six tile and DepthU combinations are new. Row 1955 reuses the binary already selected by row 1958. Both packed and external CPU launches match their native originals, with LTO on and off.

| Tile | DepthU | Newly accepted source rows | LLVM LDS bytes |
| --- | ---: | --- | ---: |
| 16×16 | 64 | 1954 | 12,928 |
| 32×16 | 64 | 1957 | 15,104 |
| 32×16 | 128 | 1955 | 30,208 |
| 64×16 | 64 | 21 | 27,648 |
| 64×16 | 128 | 9, 10, 13, 14, 16, 17, 19 | 55,296 |
| 16×64 | 64 | 1242 | 28,800 |
| 16×64 | 128 | 1176, 1182, 1238, 1243 | 57,600 |

## Source, formats and launch

The reference is `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at ROCm Libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. These rows use BF16 A and B contiguous along K, FP32 accumulation, BF16 C and D, D bias from FP32 or BF16 buffers, alpha-vector scaling and activation. Bias selectors 0 and 7 identify those two formats. The full ABI has 29 fields in 144 bytes. Packed records use 124 bytes and external records use 196 bytes. A, B, D and C retain their BF16 metadata types at byte offsets 32, 40, 72 and 80.

The source rows use wave64 MFMA16, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger, `SourceSwap=true`, `MIArchVgpr=true` and scalar stores. The selector matches table index and UID plus the row's A/B read widths and cache flags. Eight rows use native `NonTemporalA/B=4/0`, three use `0/4`, and five use `0/0`. The two activation compilation fields are true. The writer normalizes zero stagger to map 0, and the MI300X host fixture writes `0x00000001` and `0x4c010001`. At GSU1 the raw `MultipleBuffer` label still uses direct output on both host routes. The LLVM kernel guards the single-split contract. BBS rows 1640, 1738 and 1822 use WGM8 and remain outside this patch. [Pinned row scope and UIDs](gfx942-k1-kk-bbs-scope.tsv) · [Normalized writer and host data](gfx942-k1-kk-bbs-normalized-support.json)

The C++ change factors row 1958's packet and BF16 options into `make_k1_gfx942_bbs_configuration(tile, depth)`. The six new named requests choose only proven tile and DepthU pairs, while using the same grouped argument routing, LDS staging, MFMA and epilogue. Clang 20's default expression nesting rejected a 257-argument fold from type deduction in the 258-entry source table. The table now declares its element type explicitly and uses the same lookup with the existing compiler flags.

## CPU proof

The 16 captures came from native writer `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. They produce 11 distinct native HSACO hashes. Complete argument metadata matches the corresponding LLVM image built with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Both routes verify asymmetric tile edges, strides, batches, K=0, alpha=0, boundaries around one and two reduction blocks, scale, activation and both bias types. A seven-workgroup prefix verifies which outputs change. Shifted A and missing bias fail only the affected record. Across 16 source rows, each LTO mode matches 812,128 D values and preserves 1,427,104 padding or inactive slots under ordinary allocations. Each generated configuration repeats byte for byte in assembly, object and linked image. A GSU2 launch leaves records and D intact, and the issued-memory observer sees zero accesses. [Native and LLVM proof receipts](gfx942-k1-kk-bbs-proof.tsv)

Both LTO builds accept exactly these 16 additional entries across 16,659 rows in 22 pinned files, moving the count from 345 to 361. Every other inspector record is identical. Each of the 32 new row/LTO pairs emits the verified assembly through the production selector, repeats byte for byte and rejects the compact packet. All 690 prior assembly hashes match. Eight focused fixtures also verify BF16 metadata, MFMA instructions, LDS sizes and mutated source rejection. Physical GPU correctness and timing are pending. [New assembly receipts](gfx942-k1-kk-bbs-new-assembly.tsv) · [Previous assembly receipts](gfx942-k1-kn-source-swap-prior-assembly.tsv) ·

## Reproduce row 1954

Set `GENERATOR` to either LTO build and `PINNED_BBS` to the pinned YAML. The scratch `capture.sh rest`, `normalized-support.sh` and `prove-native.py` reconstruct and replay the originals. Use the `--gfx942-k1-bbs-k-k 64 16x16` scratch runner mode for this row.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_BBS" --output selected.s \
  --launch-abi standalone-v3 --solution-index 1954
"$GENERATOR" --emit-config k1-16x16-mfma16-bbs-depth64 --target gfx942 --output named.s
cmp selected.s named.s
```
