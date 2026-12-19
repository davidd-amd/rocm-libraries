# gfx90a grouped HHS with A contiguous along M

The two row-2 HHS solutions in the pinned 110CU GridBased catalogs use the
existing 32×32 K1 builders and the typed HHS launch layout. The full
epilogue, DepthU32, prefetch 2, scalar output stores and single-split
schedule stay within the verified catalog contract.

| Catalog stem | B contiguous along | Named operand layout |
| --- | --- | --- |
| `aldebaran_Cijk_Ailk_Bjlk_HHS_BH_Bias_GG_HAH_SAV` | N | `a-free` |
| `aldebaran_Cijk_Ailk_Bljk_HHS_BH_Bias_GG_HAH_SAV` | K | `a-free-b-k` |

The 144-byte, version-3 launch packet matches all 29 original writer
records. D at byte 72 and C at byte 80 each hold an eight-byte address
to FP16 data. The emitted instructions and descriptor bytes match the
existing generic FP16 K1 request. YAML selection, named selection and
repeat generation match byte for byte through the linked image within
each LTO build.

Both layouts pass the packed and external CPU replay with device LTO
off and on. Each generated image matches the pinned writer over 12
positive dispatches checking 55,928 output values and 116,374 padding
slots. The four shifted-A or missing-bias controls affect only the
targeted record. The writer's edge fixture uploads eight bytes ahead
of A. The LLVM results use the standard A allocation.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$hhs_catalog" \
    --output "$out/k1-hhs.s" --solution-index 2 --launch-abi standalone-v3
"$build/generator-llvm-ordinary" --emit-config k1-32x32-mfma16-hhs --target gfx90a \
    --output "$out/k1-hhs-named.s" --operand-layout a-free
ctest --test-dir "$build" -R '^llvm-k1-gfx90a-catalog$' --output-on-failure
```

Choose the named layout from the table for the selected catalog.
Set `TL_ROCJITSU_GFX90A_RUNNER` and `TL_ROCJITSU_GFX90A_CONFIG` in CMake
to enable linked numerical replay in this test. The catalogs are pinned at
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`.

[Catalog, writer and generated artifact hashes](gfx90a-k1-a-free-hhs.tsv) ·
[All 29 checked launch records](gfx90a-k1-a-free-hhs-launch-v3.json)
