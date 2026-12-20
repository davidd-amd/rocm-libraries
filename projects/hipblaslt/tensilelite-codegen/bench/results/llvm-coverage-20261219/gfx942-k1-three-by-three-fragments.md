# A 3×3 fragment grid covers 96×96 on gfx942

The shared MFMA16 builders now cover both tile axes with three fragments per wave. At DepthU32, two HHS source rows select the default typed configuration. The two HSS source rows have named grouped-single-split configurations. The 16,659-row pinned catalog sample gains only two HHS admissions, from 497 to 499. All 994 earlier catalog assemblies and eight prior named HSS assemblies match their hashes across both device LTO modes. [Original and LLVM artifact receipts](gfx942-k1-three-by-three-fragments-native.tsv)

## Tile coverage and resources

WorkGroup [32,8,1] contains four wave64s in a 2×2 grid. Each wave owns one 48×48 output tile. Each lane computes four output elements for each of its nine A/B fragment pairs. Independent enumeration finds every one of the 9,216 tile coordinates exactly once.

    row = 48 * (wave % 2) + 16 * row_fragment + lane % 16
    column = 48 * (wave / 2) + 16 * column_fragment + 4 * (lane / 16) + element

The traversal, reduction and stores reuse the existing fragment-grid implementation. Padded A uses 6,528 bytes and B uses 7,680 bytes. Paired LDS is 30,592 bytes with a 16,384-byte bank stride. The selected LLVM objects allocate 288 VGPRs and report zero scalar spills, vector spills or private scratch. The unrestricted HSS control uses 292 VGPRs and reports two scalar spills with LTO on. The existing grouped-single-split option removes those spills and limits the runtime input to packed and external records with GSU1.

## Source and proof

| Source format | B layout | Catalog index | Pinned UID | Selection |
| --- | --- | ---: | --- | --- |
| HHS | N | 115 | 0uR2vqc841mo | Catalog and named |
| HHS | K | 109 | 0uR2vqwVfGWl | Catalog and named |
| HSS | N | 115 | 0uR2vqd5l1Gs | Named grouped-single-split |
| HSS | K | 109 | 0uR2vqyA61PK | Named grouped-single-split |

The source selects PGR2, WGM1/XCC1, GSU1/LSU1, MFMA16, original A/B read widths 4/4, scalar stores, null accumulation and source LDS setting 0. All 29 fields in the 144-byte v3 packet match the corresponding original writer object, with 11 kernarg words preloaded at offset zero. Each native/LLVM comparison checks 415,416 D values and 78,616 untouched slots in both device LTO modes, with packed and external, edges, sparse records, a bounded prefix and deliberate operand and bias faults. The explicit HSS kernels also return without access on an ordinary packet and on both grouped routes with GSU2. The tests preserve 20,640 ordinary D slots and 101,118 D slots for each GSU2 route, with all guard values intact.

The catalog pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and the original writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. Look for aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,HSS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize. Use Bjlk for K/N or Bljk for K/K.

## DepthU64 resource screen

Ten more source rows have the same tile and wave geometry at DepthU64. Source reads are 8/8. Paired LDS still fits at 61,184 bytes, but LLVM reports 34–51 SGPR spills in the stock and grouped variants. These objects have zero VGPR spills and private bytes and allocate 465–475 VGPRs. The ten rows remain held after the resource screen. GPU performance remains unmeasured.

## Reproduce

    "$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s       --launch-abi standalone-v3 --solution-index "$INDEX"
    "$GENERATOR" --emit-config "k1-96x96-mfma16-hss-k-${B_AXIS}-depth32-grouped-single-split"       --target gfx942 --output hss.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL"       --gfx942-k1-fragmented 96x96 "$FORMAT" "$AXES" 32
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSS_HSACO" "$SYMBOL"       --gfx942-k1-grouped-single-split "$AXES" 96x96

Use B_AXIS n or k and AXES kn or kk. FORMAT is hhs or hss.
