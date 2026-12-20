# Three column fragments cover 16×192 on gfx942

Four selected gfx942 grouped source rows use three named LLVM configurations for 16×192 DepthU32. Their assembly comes from the existing launch decoder, LDS staging, MFMA16 reduction and output helpers. The pinned 16,659-row sample gains four admissions, from 484 to 488. The named and catalog routes emit identical assembly in both device LTO builds, and all 968 prior output hashes are unchanged. [Native and LLVM artifact receipts](gfx942-k1-three-column-fragments-native.tsv)

| Layout and precision | Pinned source index | Original LDS |
| --- | ---: | ---: |
| K/N HHS | 158 | 30,080 B |
| K/N HHS | 1451 | 13,696 B |
| K/N BBS | 1007 | 13,696 B |
| K/K HHS | 152 | 30,592 B |

All four original code objects expose 29 argument fields in the 144-byte standalone v3 packet and preload 11 words from offset zero. The original HHS rows 158 and 152 have a null accumulation mode and `1LDSBuffer: 0`. Rows 1451 and 1007 have `MultipleBuffer` and `1LDSBuffer: 1`, with the same verified host split count of one. The selector checks these flags, the source UID, K/N read widths 2/8 or K/K widths 2/4, WGM1/XCC1, two-block prefetch and scalar stores. CPU replay uses the actual packed and external records with M/N edges, K tails, a workgroup prefix and malformed A and bias records. Each original comparison checks 142,774 D values and 131,482 untouched slots in each device LTO mode.

Four wave64s each handle 48 columns. The lane outputs are at `row = lane % 16` and `column = 48 * wave + 16 * fragment + 4 * (lane / 16) + element`. An independent lane enumeration covers all 3,072 tile coordinates once, with 12 values per lane. A 32,768-byte bank stride and 16,512 bytes for the padded operands give 49,280 bytes of paired LDS allocation. The LLVM builds use 260 or 264 VGPRs with device LTO off or on, respectively, with zero reported spills and zero private scratch bytes.

## Adjacent rows

In the pinned catalog sample, 160 rows have a 16×192 macro tile. Six pass the exact DepthU32 source geometry and launch screen used here. Four are admitted by this patch. The two remaining HSS rows are K/N 158 and K/K 152. Their candidate objects report eight SGPR spills with LTO off and seven with LTO on, both with zero private scratch bytes. They stay unselected until the register-pressure behavior is understood.

Four other rows match the tile and wave geometry at DepthU64. Their modeled paired LDS is 98,432 bytes, while one padded bank is 32,896 bytes. They need separate proof of a single-bank publication schedule. Twenty DepthU128 neighbors exceed 64 KiB even in one padded bank, by 256 bytes. Changing the operand padding or staging is a separate design decision. These are scope estimates from source and resource checks.

## Reproduce

The pinned source is `e5f73a02845b4d3458fb4cf7c590de2e0357948c` and the original writer is `72b46468583fbf282b8b207e756133547aefc3ad`. Use the appropriate `aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize`. Use `Bjlk` for K/N and `Bljk` for K/K.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index "$INDEX"
"$GENERATOR" --emit-config "k1-16x192-mfma16-${FORMAT}-k-${B_AXIS}-depth32" \
  --target gfx942 --output named.s
cmp selected.s named.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-fragmented 16x192 "$FORMAT" "$AXES" 32
```

Use `FORMAT=hhs` or `bbs` with `B_AXIS=n` and `AXES=kn`, or use `FORMAT=hhs` with `B_AXIS=k` and `AXES=kk`.
