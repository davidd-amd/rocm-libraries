# gfx942 64×32 DepthU128 HHS catalog selection

**Ten real solution rows now select one shared gfx942 HHS kernel.** The
pinned sample grows from 150 to 160 accepted rows across 81 files and
2,719 solutions. All earlier accepted configuration selections remain
the same.

The new shape uses a 64×32 macro tile, DepthU 128, 256 threads, wave64
MFMA16, a 2×2 wave group and two M-axis matrix fragments per wave.
A/B/C/D are FP16, accumulation is FP32 and both operands are contiguous
along K. The request allocates 59,392 LDS bytes.

Use `--emit-k0-yaml INPUT --output PATH --solution-index 13 --launch-abi
standalone-v3-176` with the pinned Aquavanjaram Equality
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml`.
The other verified indices are 24, 38, 74, 125, 135, 164, 180, 220 and 221.
The equivalent named configuration is
`--emit-config k0-64x32-256-mfma16-depth128 --target gfx942 --output PATH`.
The selector checks the original full epilogue, universal packet fields,
PGR2, GSU1, Stream-K 0 and the eight replayed mapping/stagger profiles.

| Check | Verified outcome |
| --- | --- |
| Selected artifact | 20 YAML selections match the named assembly, relocatable object and linked code object byte for byte with device LTO off and on. |
| Original launch packet | All ten original writer objects match all 33 metadata fields, their types, offsets and sizes, and the 176-byte v3 segment. Both use wave64 and 256 threads. Original descriptors declare zero kernarg bytes internally and supply 176 in the note. LLVM writes 176 in both places. |
| Ordinary replay | The original writers and both LLVM images match all five scalar GEMM fixtures, including shifted and ragged strides, pointer-array and zero-K input. |
| Source launch values | The original writers and both LLVM images pass 30 replay launches with each row's packed mapping, stagger and round-robin values. They match 245,760 scalar output cells, 14,160 D padding slots and buffer bounds while applying a scale vector, beta, FP16 bias and ReLU. |
| Failing control | Removing activation changes 4,187 cells in each of the three replayed images for index 38. |
| Regression checks | All 102 existing assembly fingerprints and all eight focused K0/K1 CTest runs match their expected results. |
| Boundary checks | The selector rejects alternate ABIs, non-FP16 output, alternate operand axes, bias sources and unverified launch schedules. |

Catalog commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, source
SHA-256 `292c6449ee71d123100da75c4bf6523a47f1d1fa39c1c758e3e43036a296ac96`.
Writer software is pinned to `72b46468583fbf282b8b207e756133547aefc3ad`
with the retained native rocisa extension based on
`507324fffa540b53e9e2d4da45ddce57742c5417`. Generated and assembled
with ROCm 7.2.4 LLVM.

[Artifact receipts](gfx942-hhs-depth128-selection.tsv) · [Source packet receipts](gfx942-hhs-depth128-source-packets.tsv)
