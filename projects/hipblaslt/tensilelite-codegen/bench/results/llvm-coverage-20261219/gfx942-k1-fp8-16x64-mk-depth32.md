# gfx942 grouped FP8 on 16×64 M/K at DepthU32

The two named DepthU32 profiles reuse the existing 16×64 grouped MFMA16 builder. Both match their pinned originals on packed and external routes with device LTO off and on. The generated images reserve 14,464 bytes of LDS and report 84–92 vector registers, compared with 28,800 bytes and 140–144 vector registers for the existing DepthU64 profiles. Device timing is pending. [CPU and image receipts](gfx942-k1-fp8-16x64-mk-depth32.tsv)

| FP8 operand | Pinned native row and UID | Named LLVM profile |
| --- | --- | --- |
| A | 7 · `0uR2vqB6Ga0j` | `k1-16x64-mfma16-fp8-a-scaled-depth32` |
| B | 7 · `0uR2vqFqMgQc` | `k1-16x64-mfma16-fp8-b-scaled-depth32` |

Only the request depth changes. The profile keeps one wave along M and four along N, M-contiguous A, K-contiguous B, FP16 C/D, FP32 accumulation, prefetch two and grouped GSU1. The native and LLVM objects agree on the 31 v3 launch arguments in 160 bytes, 8-byte alignment, 11 preloaded dwords at offset zero, and 256 wave64 workitems. Packed records are 140 bytes and external records are 196 bytes.

| CPU workload | Batches per record | Exact FP16 D per launch | Untouched padding | D guards |
| --- | ---: | ---: | ---: | ---: |
| 16×64×32 | 1 | 2,048 | 1,056 | 32 |
| 24×67×65 | 2 | 6,432 | 2,208 | 32 |

Each launch checks two records with distinct ScaleA and ScaleB and active beta. The tail crosses both output tile axes and ends one element beyond two K panels. The four fixtures per side and mode give 16 generated launches and 16 paired native launches. Both LLVM profiles reproduce exact assembly, relocatable and linked bytes within each LTO mode. Wrong architecture, depth, prefetch, operand layout, output type and split workspace inputs fail before emission. The DepthU64 controls keep their exact assembly and pass the same paired native comparisons as before. All tested DepthU32 images have zero spills and private scratch. This change exposes named configurations and keeps automatic YAML admission unchanged.

## Reproduce

Use ROCm 7.2.4 LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Capture `SolutionIndex: 7` from the F8NH and HF8N HHS `Ailk_Bljk` catalogs pinned at `e5f73a02845b4d3458fb4cf7c590de2e0357948c` with writer `72b46468583fbf282b8b207e756133547aefc3ad`. Check the native SHA-256 values in the TSV and name the linked images `row7-a.hsaco` and `row7-b.hsaco`. Run from the generator source with both LTO configurations.

```bash
for side in a b; do
  python3 -B test_llvm_k1_yaml.py --program "$build/generator-llvm-ordinary" \
    --reference tests/fixtures/k1/kernel.s --llvm-mc "$LLVM_BIN/llvm-mc" \
    --llvm-readobj "$LLVM_BIN/llvm-readobj" --ld-lld "$LLVM_BIN/ld.lld" \
    --rocjitsu-runner "$runner" --rocjitsu-config "$gfx942_config" \
    --fp8-native-dir "$native_refs" --grouped-fp8-16x64 "$side" --fp8-depth 32
done
```
