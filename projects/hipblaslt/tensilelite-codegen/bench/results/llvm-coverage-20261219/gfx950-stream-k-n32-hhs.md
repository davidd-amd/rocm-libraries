# gfx950 32×32 and 32×64 Stream-K with FP16 output

Two named FP16-output profiles reuse the existing four-part Stream-K queue, input staging, FP32 partial workspace and ordered fold. The 32×64 profile also uses the previously proved second-column-fragment workspace mapping. The existing HHS output builder loads FP16 C and stores FP16 D after scaling, bias, and activation. The production patch adds ten lines of request and selection code.

| Origami row | SolutionUID | Tile | Named configuration |
| --- | --- | --- | --- |
| 180 | `0uR2gHqaPdee` | 32×32 | `k0-32x32-sk5-split4-depth128-hhs-kn` |
| 179 | `0uR2gHqaNaSz` | 32×64 | `k0-32x64-sk5-split4-depth128-hhs-kn` |

The catalog is `gfx950/gfx950/Origami/gfx950_Cijk_Alik_Bjlk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml` under the pinned Tensile logic at ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417`. The catalog SHA-256 is `11fd84b6e2e8850eecabbc88970f630c6c9311f674ecb849eaa0c73bf75f6d70`. The rows use K-contiguous A, N-contiguous B, DepthU128, PGR2, a 2×2 wave64 workgroup, the 216-byte version-3 packet and scalar workspace slots. Four-part catalog selection admits row 180. Select row 179 by its explicit name.

## CPU evidence

Both device LTO modes assemble and link repeatable artifacts. The generated images match all 41 ordered native kernarg records, wave64, 256-thread limit, and the 11-word preload at offset zero. The four basic fixtures check 75,177 D cells and all in-bounds FP32 partial values per image. They include complete tiles, ragged M/N, a K tail of one element, batched inputs, and an order-sensitive sum. The second-fragment marker checks all 16,384 slots across the four FP32 workspace planes of two complete 32×64 tiles, using eight workgroups for eight items.

Epilogue fixtures exercise active beta and scale, both FP32 and FP16 biases, ReLU, null A/B at zero alpha, and null C at positive-zero beta. The replay verifies front and back FP16 D guards, output padding, workspace guards and queue/arrival state. Seven invalid packets per generated image preserve output and workspace. Row 180 catalog selection generates the existing named image byte for byte with LTO on and off. All 206 other records in its catalog retain their selection results. Wrong part counts, version-2 arguments, altered prefetch or store settings, row 179 and the separate BF16-output row 181 are rejected before output.

The raw native kernel descriptor stores zero in its kernarg-size field. The existing named image and the byte-identical catalog image store 216. All three report 216 bytes in ELF metadata, match all 41 argument records and preload 11 words at offset zero. Physical GPU correctness remains pending.

| Tile | Native LDS | LLVM LDS | LLVM VGPRs off/on | LLVM scalar spill words off/on |
| --- | ---: | ---: | ---: | ---: |
| 32×32 | 17,920 B | 4,484 B | 88/92 | 0/0 |
| 32×64 | 26,624 B | 6,788 B | 140/140 | 0/2 |

Both generated shapes have zero vector spills and private memory. The [linked-object receipt](gfx950-stream-k-n32-hhs.tsv) records the native and generated hashes and resources. Physical GPU timing remains unmeasured.

## Reproduce

Build with the pinned ROCm 7.2.4 LLVM 22 SDK and run the focused Stream-K CTest with device LTO off and on. Set `YAML` to the pinned HHS catalog above. Configure the existing rocJitsu runner to exercise CPU dispatches.

```bash
ctest --test-dir "$BUILD" -R '^llvm-k0-gfx950-stream-k$' --output-on-failure
"$BUILD/generator-llvm-ordinary" --emit-config k0-32x32-sk5-split4-depth128-hhs-kn \
  --target gfx950 --output row180-llvm.s
"$BUILD/generator-llvm-ordinary" --emit-k0-yaml "$YAML" --output row180-yaml.s \
  --solution-index 180 --stream-k-parts 4
cmp row180-llvm.s row180-yaml.s
"$BUILD/generator-llvm-ordinary" --emit-config k0-32x64-sk5-split4-depth128-hhs-kn \
  --target gfx950 --output row179-llvm.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX950_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx950-stream-k-split4-depth128-hhs-workspace-markers 32x64
```

Use the exact catalog and solution index above when capturing the native writer. The 32×32 marker command takes `32`. The existing `180-32x64-hss-kn` benchmark continues to use HSS with FP32 C/D.
