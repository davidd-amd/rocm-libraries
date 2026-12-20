# gfx950 32×32 Stream-K for FP16 and BF16 inputs

Seven pinned Origami sources now select the existing four-part FP32 workspace and ordered fold using a 32×32 tile. FP16 and BF16 inputs each cover all four operand orientations in the tested cohort, with FP32 output for every profile. The seven additions are selected explicitly through `--stream-k-parts 4`. [Native and LLVM code-object receipts](gfx950-stream-k-32x32-layouts-native.tsv)

| Contiguous A/B axes | Original row | FP16 input | BF16 input |
| --- | ---: | --- | --- |
| M/N | 164 | New | New |
| M/K | 181 | New | New |
| K/N | 181 | Existing control | New |
| K/K | 195 | New | New |

Each source uses logical DepthU128, a 2×2 wave64 grid, PGR2, LocalSplitU1, scalar output stores and the original 216-byte version-3 all-split packet. The shared LLVM builder stages 32 K elements at a time in one LDS bank. Its objects allocate 4,484 B of LDS with no spills or private allocation and use 88 VGPRs with device LTO off and 92 with it on. The originals use 17,408–18,432 B of LDS. These are object measurements.

The source catalogs are `gfx950_Cijk_{Ailk,Alik}_{Bjlk,Bljk}_{HSS,BSS}_BH_BiasS_HAS_SAV_UserArgs.yaml` under `gfx950/gfx950/Origami` in the pinned Tensile logic at ROCm Libraries 507324fffa540b53e9e2d4da45ddce57742c5417.

## CPU verification

In each device LTO mode, the generated objects match all 41 ordered ABI records of the corresponding writers. Each pair matches 75,177 D cells in four launches covering complete and edge tiles, uneven K tails, nonuniform grids and order-sensitive folding. The workspace checks cover all four FP32 partial planes, arrival counters and buffer guards. A separate marker launch distinguishes rows, columns, batches and parts. The epilogue checks active alpha and beta, the scale vector, bias, a null A/B launch with zero alpha and disabled ReLU. Seven malformed schedules leave the output and workspaces untouched per generated image.

The M/N fixture reuses the B batch-stride alignment used for K/N. It preserves the same B values when padding the gap between batches.

Across 1,656 rows in the eight pinned catalogs, four-part inspection increases from eight to 15 accepted rows in each LTO mode. The 14 new YAML and named emission comparisons match the replayed probe bytes and repeat on a second run. All 80 previous named assemblies keep their recorded bytes. Both LTO modes reject the new rows when asked for two or three parts.

## 96×32 resource boundary

All 16 96×32 images also assemble and match the native packet fields. Both LTO modes report zero private bytes and record 17 or 19 scalar spills. The seven new 96×32 sources stay outside selection, and their emission requests stop before writing output in both LTO modes. The existing K/N HSS profile keeps its previous bytes. [96×32 resource receipts](gfx950-stream-k-32x32-layouts-depth128-96x32-resources.tsv)

## Reproduce

Use host Clang 20.1.2 and AMD LLVM 22.0.0git from ROCm 7.2.4. Run `ctest --test-dir "$BUILD" -R '^llvm-k0-gfx950-stream-k$' --output-on-failure` with device LTO off and on.

    "$BUILD/generator-llvm-ordinary" --emit-k0-yaml "$PINNED_CATALOG" --output selected.s \
        --solution-index "$ROW" --stream-k-parts 4
    "$BUILD/generator-llvm-ordinary" --emit-config "k0-32x32-sk5-split4-depth128-${PRECISION}-${AXES}" \
        --target gfx950 --output named.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX950_PROFILE" "$HSACO" "$SYMBOL" \
        --gfx950-stream-k-n32-layout 32 "$PRECISION" "$AXES" parts

Use hss or bss for precision, and mn, mk, kn or kk for axes. For the existing FP16 K/N control use `k0-32x32-sk5-split4-depth128`. The runner also accepts markers, epilogue and rejections. Native and LLVM images use the same positive fixtures. GPU timing remains unmeasured.
