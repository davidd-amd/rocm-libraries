# Paired DepthU64 staging covers 96×32 on gfx942

The shared MFMA16 builders handle this 3×1 fragment grid with paired DepthU64 staging. Four pinned HHS/BBS source rows select the default typed configurations. Two HSS source rows have named grouped-single-split configurations. [Native and LLVM artifact receipts](gfx942-k1-96x32-depth64-fragments-native.tsv)

## Tile and resource checks

Four wave64s in a 2×2 wave grid each cover 48×16 outputs. Every lane computes four elements in each of three row fragments. Independent enumeration covers all 3,072 coordinates once.

    row = 48 * (wave % 2) + 16 * row_fragment + lane % 16
    column = 16 * (wave / 2) + 4 * (lane / 16) + element

WorkGroup [32,8,1] contains 256 threads. Each thread stages 24 A and 8 B half elements per DepthU64 block. The paired padded LDS layout uses 13,056 bytes for A, 5,120 for B and a 32,768-byte bank stride. The resulting objects allocate 50,944 LDS bytes and 228 VGPRs with zero scalar spills, vector spills and private bytes. The unrestricted HSS builds spill five scalar registers with LTO on. The existing grouped-single-split setting produces the spill-free versions.

## Source and launch contract

| Layout | Precision | Row | UID | A/B reads | Native accumulator and NonTemporalA |
| --- | --- | ---: | --- | --- | --- |
| K/N | BBS | 72 | 0uR2vqVXSMMr | 2/8 | MultipleBuffer / 4 |
| K/N | HHS | 251 | 0uR2vqc0gesP | 8/8 | null / 0 |
| K/N | HHS | 516 | 0uR2vqbl4mgU | 2/8 | MultipleBuffer / 4 |
| K/N | HSS | 251 | 0uR2vqd0tkZ6 | 8/8 | null / 0 |
| K/K | HHS | 239 | 0uR2vqwM81Cz | 8/8 | null / 0 |
| K/K | HSS | 239 | 0uR2vqy5MRPd | 8/8 | null / 0 |

The exact source rows use PGR2, GSU1/LSU1, WGM1/XCC1, scalar stores, native 1LDSBuffer 1 and zero NonTemporalB. The selector checks the source read widths, mode fields and UID. The named HSS profiles require packed or external arguments with GSU1. The native source field permits host GSU tuning, so those HSS rows stay outside automatic catalog selection.

Each generated object matches all 29 ordered fields of the original 144-byte v3 packet, with 11 words preloaded from offset zero. Both LTO modes pass packed and external replay with 143,160 D values and 85,656 untouched slots checked per pair, including edge dimensions, sparse records, prefix dispatch and malformed operand and bias records. Valid ordinary packets preserve 7,328 D slots without accessing matrix buffers. Valid packed and external GSU2 packets preserve 34,814 D slots per route without accessing matrix buffers. These guard counts apply independently to both restricted HSS layouts in both LTO modes.

Inspection across 16,659 pinned source rows rises from 499 to 503 accepted entries in each LTO mode. All 998 prior catalog assembly comparisons and all 12 prior restricted named comparisons match their respective hashes. The eight newly selected assemblies match the replayed probe bytes, are repeatable and refuse the compact v3 and universal v2 packet requests before output.

The catalog pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. The source files are aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,HSS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize. GPU latency remains unmeasured.

## Reproduce

Run the catalog fixture with `ctest --test-dir "$BUILD" -R '^llvm-k1-gfx942-catalog$' --output-on-failure` for each device LTO setting.

    "$GENERATOR" --emit-k1-yaml "$PINNED_HHS_OR_BBS" --output selected.s \
        --launch-abi standalone-v3 --solution-index "$INDEX"
    "$GENERATOR" --emit-config "k1-96x32-mfma16-hss-k-${B_AXIS}-depth64-grouped-single-split" \
        --target gfx942 --output hss.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
        --gfx942-k1-fragmented 96x32 "$FORMAT" "$AXES" 64
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSS_HSACO" "$SYMBOL" \
        --gfx942-k1-grouped-single-split "$AXES" 96x32

Use B_AXIS n or k, AXES kn or kk and FORMAT hhs, hss or bbs. The BBS source uses B_AXIS n.
