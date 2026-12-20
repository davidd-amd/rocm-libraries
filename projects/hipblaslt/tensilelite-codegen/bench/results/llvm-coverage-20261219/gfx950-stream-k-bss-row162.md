# gfx950 BSS Stream-K row 162

The BSS row uses BF16 inputs and FP32 C and D. It reuses the four-part
160×32 queue, scalar staging and ordered workspace fold used by the HSS
kernel. The typed request selects BF16 MFMA and gives A and B BF16 pointer
metadata at byte offsets 32 and 40. All 41 argument fields match the
original writer in a 216-byte launch packet.

The original and both LLVM builds match 75,177 output elements and the
associated four FP32 partials on four CPU workloads. The cases cover
cancellation order, uneven K blocks, and batched M/N/K edges. Separate
checks cover scale, bias, active beta, null operands with zero alpha,
and removal of ReLU. The new LLVM images use 13,188 bytes of LDS.
All 38 assembly comparisons for the earlier HSS profiles were identical
across both device LTO builds.
Physical GPU correctness and timing remain pending.

| Linked image | SHA-256 |
| --- | --- |
| Original TensileLite writer | `308746653b5e808af82efe34cf3d4b156d8487ca6b76b82ccc07505e6a336dce` |
| LLVM, LTO off | `0af797325108ddcd0e3fd84230a97bc4f52346a02606dd310c1df8a0fbe5ffb5` |
| LLVM, LTO on | `2f5d5def095c44b265f8235176e83732e46cffcd82c3fec8c2d5d5459599a766` |

Use the gfx950 Origami BSS T/T source
`gfx950_Cijk_Alik_Bjlk_BSS_BH_BiasS_HAS_SAV_UserArgs.yaml` pinned at
`507324fffa540b53e9e2d4da45ddce57742c5417`, catalog SHA-256
`91e18f4e69f679b254a9d3f01fffbad439a70aa2715625bee79f2ac749877a6b`.
Row 162 has UID `0uR2gHotteih`. Select it explicitly under the same
[toolchain and CPU runner](README.md#catalog-selection-for-gfx950-stream-k)
used by the other Stream-K profiles.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row162-bss.s" --solution-index 162 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
