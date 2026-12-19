# gfx942 MFMA16 with deeper K blocks

The same scalar LDS staging, MFMA16 reduction and output builders cover
seventeen tile and depth combinations. A scan of 164 pinned catalogs
identified **130 more usable rows from sixteen distinct requests**.
Every row generates identical assembly through YAML and the named
configuration in both device LTO settings.

| What was tested | Result |
| --- | --- |
| Sixteen tiles from 32×32 through 128×128 at DepthU64, plus 64×64 at DepthU128 | 408 distinct linked binaries across four layouts, three precision combinations and both LTO settings |
| Aligned, shifted, batched, pointer-array and zero-K inputs | All 2,040 rocJitsu launches matched the CPU and preserved padding |
| Original HHS rows 2, 17, 21 and 22 | All 33 version-3 argument records match. The original and LLVM each passed the same five workloads per row and produced identical numerical and padding logs |
| Resources from linked LLVM metadata | All objects fit gfx942's 65,536-byte LDS budget. 386 report zero private scratch bytes and 22 report 12–108 bytes |

The 256-thread profiles use a 2×2 wave group and prefetch 2. DepthU64
and DepthU128 use the same MFMA loop with four or eight 16-K steps per
block. When padding would exceed the LDS budget, the builder uses
unpadded LDS banks. FP16 and BF16 pointer types appear in the launch
metadata while the 176-byte argument packet keeps the same field widths
and offsets.

## Reproduce

Use the pinned ROCm 7.2.4 LLVM toolchain and the functional MI300X
rocJitsu profile. For each device LTO setting, repeat the second command
with `--precision f16 f32`, `--precision f16 f16` and
`--precision bf16 bf16`, each with a separate output directory.

```sh
generator-llvm-ordinary --emit-config k0-128x96-256-mfma16-depth64 \
  --target gfx942 --output kernel.s --cd-format f16
python3 -B bench/verify-operand-layouts.py --gfx942-deep-tiles --target gfx942 \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" \
  --precision f16 f16 --output "$out/gfx942-f16-f16"
```

The catalog sample uses ROCm libraries source commit
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The four original
comparison rows come from
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml`.
The machine-code and numerical receipts are CPU results.
GPU timing and the costs of compact LDS or scratch accesses remain open.

[Configuration matrix](gfx942-deep-mfma16-results.tsv) · [Source-row selections](gfx942-mfma-source-selections.tsv) · [Fresh linked hashes](gfx942-mfma-linked-configurations.tsv) · [Original-writer comparisons](gfx942-deep-mfma16-writer.tsv)
