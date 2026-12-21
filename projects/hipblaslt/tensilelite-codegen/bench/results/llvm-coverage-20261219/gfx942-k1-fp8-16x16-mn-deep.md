# gfx942 grouped FP8 on 16×16 M/N at DepthU64 and DepthU128

**Four named profiles reuse the existing FP8 generator for deeper grouped GEMMs.** Each matches its exact pinned TensileLite original in both LTO modes on packed and external CPU launches. DepthU128 reports substantially higher register counts in the linked ELF. Physical GPU acceptance and timing remain pending. [Image hashes and proof counts](gfx942-k1-fp8-16x16-mn-deep.tsv)

| DepthU | FP8 side | Native row and UID | New profile |
| ---: | --- | --- | --- |
| 64 | A | 34 · `0uR2vq0RGkf0` | `k1-16x16-mfma16-fp8-a-scaled-a-m-b-n-depth64` |
| 64 | B | 34 · `0uR2vq1uYqO3` | `k1-16x16-mfma16-fp8-b-scaled-a-m-b-n-depth64` |
| 128 | A | 401 · `0uR2vq0FJzLN` | `k1-16x16-mfma16-fp8-a-scaled-a-m-b-n-depth128` |
| 128 | B | 401 · `0uR2vq1ihB4f` | `k1-16x16-mfma16-fp8-b-scaled-a-m-b-n-depth128` |

The requests fix the reduction depth, FP8 operand, 16×16 tile, A-M/B-N layout, FP16 C/D, FP32 accumulation, prefetch 2 and grouped GSU1. The app adds 18 lines of typed request declarations and uses the same staging, reduction and output implementation as DepthU32. All 31 v3 fields match the native records, with a 160-byte kernel argument segment aligned to eight bytes, 11 preloaded dwords from offset zero and one wave64. Both routes use the original 140-byte packed and 196-byte external projections.

## Proof

Each profile and LTO mode matches six native comparisons: aligned, edge/tail and active epilogue on both routes. All cases compare exact FP16 D bits, padding, guards and unchanged argument records. Aligned cases use 16×16×64 or 16×16×128 with one batch. The edge and epilogue cases use 24×19×129 or 24×19×257 with two batches, two records, independent ScaleA/ScaleB values and active beta. Optional output cases add row scale, FP32/FP16 D bias, ReLU and Clamp.

The checks compare repeat assembly, ELF object and linked code-object bytes. The request validator rejects alternative targets, formats, depths, prefetch, operand layout and partial workspace before it writes assembly. Per LTO mode, 35 focused CTests pass. Ten existing grouped FP8 profiles retain their exact assembly, ELF and linked bytes, including four DepthU32 controls. Another 34 previous assembly commands and all 9,082 mixed-FP8 catalog inspector decisions retain exact bytes. The 80 prior M/K simulator receipts also match.

| DepthU | Image | LDS bytes | VGPR metadata A / B | SGPR metadata A / B | SGPR spills A / B | Descriptor next-free VGPR A / B | Descriptor accumulator offset A / B |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 64 | Native | 13,312 | 80 / 80 | 70 / 70 | 0 / 0 | 84 / 84 | 80 / 80 |
| 64 | LLVM LTO off | 12,928 | 200 / 200 | 94 / 94 | 0 / 0 | 200 / 200 | 196 / 196 |
| 64 | LLVM LTO on | 12,928 | 172 / 172 | 96 / 96 | 0 / 0 | 172 / 172 | 168 / 168 |
| 128 | Native | 26,624 | 110 / 110 | 70 / 70 | 0 / 0 | 116 / 116 | 112 / 112 |
| 128 | LLVM LTO off | 25,856 | 357 / 354 | 106 / 106 | 15 / 15 | 357 / 354 | 256 / 256 |
| 128 | LLVM LTO on | 25,856 | 295 / 295 | 106 / 106 | 84 / 84 | 295 / 295 | 256 / 256 |

All eight generated images use zero private scratch bytes and zero vector spills. The DepthU128 tests gate those two fields. DepthU64 also requires zero scalar spills. DepthU128 emits 30 static lane-copy instructions with LTO off and 85 with LTO on, on either FP8 side. The descriptor columns are the assembly values of `.amdhsa_next_free_vgpr` and `.amdhsa_accum_offset`.

## Reproduce

Use the pinned ROCm 7.2.4 LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Select the native data in the TSV from the gfx942 F8NH/HF8N HHS FreeSize catalogs at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, recreated with writer `72b46468583fbf282b8b207e756133547aefc3ad`. Name the four originals `mn-row34-a.hsaco`, `mn-row34-b.hsaco`, `mn-row401-a.hsaco` and `mn-row401-b.hsaco` in the native directory. Run from the standalone generator source directory with `DEPTH=64` or `128` and `SIDE=a` or `b`.

```sh
python3 -B test_llvm_k1_yaml.py --program "$GENERATOR" --reference tests/fixtures/k1/kernel.s \
    --llvm-mc "$LLVM_BIN/llvm-mc" --llvm-readobj "$LLVM_BIN/llvm-readobj" --ld-lld "$LLVM_BIN/ld.lld" \
    --grouped-fp8-16x16-mn "$SIDE" --fp8-depth "$DEPTH" --rocjitsu-runner "$ROCJITSU_RUNNER" \
    --rocjitsu-config "$GFX942_PROFILE" --fp8-native-dir "$NATIVE_DIR"
```
