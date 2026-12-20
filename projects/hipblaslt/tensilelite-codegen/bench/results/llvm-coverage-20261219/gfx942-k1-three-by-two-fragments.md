# A 3×2 fragment grid covers 48×128 on gfx942

The shared MFMA16 traversal, staging, reduction and output builders generate the 48×128 tile from a typed 3×2 fragment grid. Five configurations cover six pinned rows across HHS, HSS and BBS. [Native and LLVM artifact receipts](gfx942-k1-three-by-two-fragments-native.tsv)

## Geometry

Four wave64s each cover 32 columns and all 48 rows. Each lane contributes four output elements in each of six fragment pairs. Independent enumeration finds every one of the 6,144 output coordinates once.

    row = 16 * row_fragment + lane % 16
    column = 32 * wave + 16 * column_fragment + 4 * (lane / 16) + element

Each wave uses three A fragments and two B fragments. It reuses each A fragment for two MFMA calls and each B fragment for three. The padded A region uses 3,328 bytes, B uses 10,240 bytes and the bank stride is 16,384 bytes. Paired LDS occupies 29,952 bytes. The generated objects use 208 VGPRs with device LTO off and 196–200 with it on. They report zero scalar spills, vector spills and private scratch. HSS uses the same default launch configuration here. Earlier shapes with an explicit single-split restriction retain their named configuration.

## Native comparison

| B layout | Precision | Source indices | Read widths A/B | Accumulation / source LDS setting |
| --- | --- | --- | --- | --- |
| N | HHS | 127 | 2/8 | null / 0 |
| N | HHS | 1453 | 2/8 | MultipleBuffer / 1 |
| N | HSS | 127 | 2/8 | null / 0 |
| N | BBS | 1009 | 2/8 | MultipleBuffer / 1 |
| K | HHS | 121 | 2/4 | null / 0 |
| K | HSS | 121 | 2/4 | null / 0 |

The source rows use DepthU32, PGR2, MFMA16, WorkGroup [16,16,1], wave group [1,4], scalar stores, WGM1/XCC1, GSU1 and LSU1. The catalog matches each UID, source read widths and source LDS and accumulator fields. The original writer uses 28,416 bytes of LDS in the null-accumulation objects and 12,032 bytes in the two MultipleBuffer objects. The verified host launch split count is one for both source modes.

Each original-to-LLVM comparison matches all 29 fields in the 144-byte v3 packet and 11 preloaded argument words at offset zero. Both device LTO modes run packed and external records through tile and K edges, sparse records, prefix launch and malformed operand and bias tests. Each pair compares 275,640 D values and 103,320 untouched slots. GPU latency remains unmeasured.

The catalog pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and the original writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. The source files are aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,HSS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize.

## Reproduce

    "$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --output selected.s       --launch-abi standalone-v3 --solution-index "$INDEX"
    "$GENERATOR" --emit-config "k1-48x128-mfma16-${FORMAT}-k-${B_AXIS}-depth32"       --target gfx942 --output named.s
    cmp selected.s named.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL"       --gfx942-k1-fragmented 48x128 "$FORMAT" "$AXES" 32

Use B_AXIS n or k with AXES kn or kk. FORMAT is hhs, hss or bbs. The BBS row uses B_AXIS n.
