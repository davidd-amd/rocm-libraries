# gfx942 HHS split-K rows 303 and 95

**Both 128×128 profiles reuse the current MFMA16, DepthU64/PGR2, traversal
and FP32 workspace emitters.** A typed four-plane selection lets those
emitters consume the ordinary GSU4 launch. The existing host-side
conversion contract now derives the `PostGSU4` helper from the split count.
CPU replay matches the native outputs. LLVM's linked images use
65,536 bytes of LDS compared with 34,816 bytes in the pinned originals.
Hardware correctness and performance for this pair are pending.

| Source row | GEMM packet | Converter packet | Complete correctness cases per image |
| --- | --- | --- | ---: |
| 303 | v3, 33 fields, 176 bytes | 128 explicit bytes, 384 total | 12 |
| 95 | v3, 26 fields, 136 bytes | 96 explicit bytes, 352 total | 6 |

Both catalog entries have FP16 A/B/C/D with A and B contiguous along K.
Their exact ordinary non-coalesced MultipleBuffer schedule uses four
planes, round-robin workgroups, WGM8/XCC1 and Y stagger64/stride512/shift2.
The replay packs `0x22404004` and `0x4c010008` for the pinned 304-CU
MI300X case. The unchanged workspace builder adds
`split_index * (M * N * batches)` under the host's packed strides.
The gemm launch routes both C and D to the FP32 workspace. The converter
receives final C/D strides and a separate workspace address. The code
reuses scalar stores independent of the source writer's vector width of
four. Conversion retains the host's vector-width choice for the final D.

Rows 303 and 95 explicitly require `--narrow-split-workspace 4` and
`--launch-abi standalone-v3-176` or `standalone-v3-136`. The selector
checks each UID, exact geometry, original mapping and stagger settings,
strided HHS data and epilogue declarations, and source vector widths.
The runtime guard requires ordinary non-coalesced round-robin GSU4. A
two-split launch, a launch with round-robin cleared and a coalesced
launch issue no memory operations. Two-plane output for rows 327 and
119 keeps all four recorded assembly hashes across the two LTO modes.
The HHS four-plane check admits rows 303 and 95 across the 72 pinned
Equality catalogs and 3,929 rows in each mode. The same selector also
admits the [verified BBS row 32](gfx942-bbs-row32.md).

## What the checks cover

| Replay result per image | Row 303 | Row 95 |
| --- | ---: | ---: |
| FP32 workspace values compared | 1,789,508 | 1,123,860 |
| Valid FP16 D elements compared | 447,377 | 280,965 |
| FP16 D padding slots checked | 24,753 | 15,497 |

The complete fixtures cover batch edges, tails, an empty split, WGM
remainder tiles and converter widths 1, 2 and 4. Row 303 also covers
FP16 and FP32 bias, row scale and ReLU. On a two-workgroup prefix of the
ordinary grid, each native and LLVM GEMM writes only the first workspace
plane. Deliberately moving the GEMM or converter workspace pointer
by four bytes causes its respective oracle to fail. The part checks use
an independent CPU reference. Bounds checking stays enabled throughout.

Both linked LLVM builds have the same notes as the pinned writers for
every ordered GEMM argument, wave64, workgroups of 256 and the 11-word
preload. The writer's descriptor size word is zero and the LLVM
descriptor contains the full size, as for the earlier two-plane rows.
The `llvm-k0-gfx90a-kernel` CDNA integration test and
`gsu-workspace-test` both pass in both modes. Both LLVM builds use no private scratch. Their VGPR metadata counts
are 489 with device LTO off and 388 with LTO on. The linked native
objects report 103 VGPRs before considering the separate accumulator
register allocation. Two candidate invocations per mode match
assembly, relocatable ELF and linked ELF byte for byte.

## Sources and replay commands

Use the gfx942 Aquavanjaram Equality catalogs pinned at
`e5f73a02845b4d3458fb4cf7c590de2e0357948c` under
`projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
Row 303 with UID `0uR2vpka1qgE` uses
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml`
with SHA-256 `292c6449ee71d123100da75c4bf6523a47f1d1fa39c1c758e3e43036a296ac96`.
Row 95 with UID `0uR2vpl0tAqV` uses
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_UserArgs.yaml`
with SHA-256 `bda7bba76b55415ccd84aa59d13b5bdd6b0d83c75ed2b43850d69e87f106fe9a`.

Use [row 327's pinned writer and toolchain recipe](gfx942-k0-split-row327.md#repeat-the-comparison).
Keep only the exact solution and its original declarations for native
GEMM capture. Set the isolated converter generation cap to
`GlobalSplitUPGR=4`. The pinned host selects cap four from the active
four splits. The six full converter symbols and three compact symbols
retain the argument layout of their `PostGSU2` counterparts.
The linked SHA-256 values follow.

| Artifact | Row 303 | Row 95 |
| --- | --- | --- |
| Pinned GEMM | `329a660967b60807e1ac90141eb4b78ba5135def58418b4260eb75f098f4699f` | `5a3d91b08f0eb5778c8bf8509da4543708f172dc61704308393a7a1798dee1d9` |
| Pinned converter | `a632442504450c40086527ab765835bc895a7b67477082561ad0635abde66adb` | `52a76dde1d0caa7198cf99a81cfdb088f9e9c370342d321818e30e8d2e87618e` |
| LLVM device LTO off | `e3834b601199246167b09ad0eece0a3ed4a55f2eb716ba0f6e311023cd90996a` | `312ba099a420285f9be72395ffac2367d3bd489a49a6aa76270c93074e334099` |
| LLVM device LTO on | `6432d6499c252f858cb99d18b9229854ed0c71f8ed5cc609816b0abf5e770ae3` | `7791f5a4f320653fc1c24f4040ec14cd93faf664ee0ad5c990c706ebcc51daee` |

Set `row=303` and `abi=176` for the full row, or `row=95` and
`abi=136` for the compact row. Use the matching catalog and converter.
Repeat with a separate build directory for each device LTO mode.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --output "$out/kernel.s" \
  --solution-index "$row" --narrow-split-workspace 4 --launch-abi "standalone-v3-$abi"
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
for image in "$original" "$out/kernel.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2; exit}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    "--gfx942-narrow-split-row$row" "$converter"
done
ctest --test-dir "$build" -R '^(llvm-k0-gfx90a-kernel|gsu-workspace-test)$' \
  --no-tests=error --output-on-failure
```
