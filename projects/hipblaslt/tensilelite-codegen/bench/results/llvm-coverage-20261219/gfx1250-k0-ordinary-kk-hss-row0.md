# gfx1250 ordinary K/K HSS row 0

One named 256×128 DepthU64 scalar profile now accepts both alpha sources used by the pinned K/K writer. It reuses the existing 8×4 WMMA traversal, scalar operand staging and output functions. Both A and B are contiguous along K. Hardware verification remains pending.

The source is row 0, UID `0uU7R9E57Kti`, in `gfx1250/GridBased/gfx1250_Cijk_Alik_Bljk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml` at commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its exact selection is M128×N128×K128, batch 1, with pitches 128. It uses wave32, 128 threads, PGR2, FP16 A/B and FP32 C/D. The native source sets `UseScaleAlphaVec: 5`.

## Reused alpha behavior

When bit 11 of the packed GSU word at byte 4 of the kernarg block is clear, the kernel reads inline alpha and optionally multiplies by a per-row scale vector. When the bit is set, the ordinary strided GSU1 route reads one FP32 alpha from the pointer at byte 104 of the same block, then clears the vector-scale input before running the existing output path. The same generated image handles both cases. The explicit ordinary Tensor DMA option covers K/N and M/N.

## CPU verification

The tests run the pinned writer and both LLVM builds on the same inputs with buffer bounds enabled. The scalar-alpha fixtures set inline alpha to 2 and upload exactly one FP32 scalar. The full and edge fixtures test each of 0.5 and negative zero.

| Alpha source and fixture | FP32 D values checked per replay | D padding checked |
|---|---:|---:|
| Inline, exact catalog shape | 16,384 | 24 |
| Inline or device scalar, full tile | 32,768 | 2,072 |
| Inline or device scalar, batched edge and K129 | 66,306 | 3,918 |
| Inline zero with null A/B or zero beta with null C | 66,306 | 3,918 |
| Vector scale or device scalar with bias and ReLU | 646 | 286 |

Scalar 0.5 with FP32 bias and scalar negative zero with FP16 bias both preserve beta-active C, ReLU and output padding. Removing ReLU changes 323 outputs in each writer or LLVM replay. Six malformed scalar-alpha launches leave D intact with operand storage and argument records unmapped. They cover a null scalar pointer, GSU2, packed records, external records, pointer-array batches and zero M.

Both LTO builds match all 33 original v3 launch arguments in the 176-byte segment. Each generates identical assembly, relocatable ELF and linked HSACO twice. They use 0 LDS, 0 scratch and 0 VGPR spills. The K/N scalar and DMA, M/N, M/K and grouped K/N HHS and one-wave K/K control assemblies retain their exact bytes. Ten focused CTests pass in each LTO mode. The named K/K profile rejects prefetch 1, FP16 C/D, either M-contiguous layout and a Tensor DMA request.

## Reproduce

Use the pinned LLVM 22 SDK, with one build per `TL_ENABLE_LLVM_LTO=OFF` and `ON`. Supply the original image using `TL_GFX1250_K0_KK_HSS_ROW0_NATIVE` and the existing `TL_ROCJITSU_GFX1250_RUNNER` and `TL_ROCJITSU_GFX1250_CONFIG` paths.

```bash
cmake --build "$build" --target generator-llvm-ordinary
ctest --test-dir "$build" -R '^llvm-k0-gfx1250-kk-hss-row0(-rocjitsu)?$' --output-on-failure
"$build/generator-llvm-ordinary" --emit-config k0-256x128-depth64-wmma32-kk-device-alpha \
  --target gfx1250 --output ordinary-kk.s
```

| Linked image | SHA-256 |
|---|---|
| Pinned writer | `f698267f4665c1bb9aa65a88f925a875b4cdc88e86cf3efc5d4bbc036c5e35e9` |
| LLVM LTO off | `18ec9683986907aa7dbb26fa2bcedf0cdca33b16e7f59a0a90077d49d008f469` |
| LLVM LTO on | `21cf4ad38159de6ab454a4a514e273449bcdae8893264606f9a2990989202b16` |
