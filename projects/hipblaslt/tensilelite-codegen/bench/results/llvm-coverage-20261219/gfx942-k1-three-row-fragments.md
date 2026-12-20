# Three row fragments cover 192×16 on gfx942

The same MFMA16 traversal and reduction can compose three A fragments with one shared B fragment. Three native HHS rows select two existing-style typed LLVM configurations. Three HSS rows establish two named grouped-single-split kernels. Their named launch contract requires packed or external arguments and GSU1. The original 16,659-row sample gains only the three HHS admissions, from 488 to 491. All 976 earlier YAML assemblies and four named 16×192 HSS assemblies match hashes across both device LTO builds. [Original and generated object receipts](gfx942-k1-three-row-fragments-native.tsv)

## Geometry and proof

WorkGroup [64,4,1] gives 256 threads in four wave64s. Each wave owns a band of 48 rows. A lane handles three row fragments and four output columns per fragment. Independent enumeration checks every output coordinate exactly once.

    row = 48 * wave + 16 * fragment + lane % 16
    column = 4 * (lane / 16) + element

These operations already exist in the shared traversal. The geometry uses three row fragments and one column fragment. It allocates 13,056 bytes for the padded A region, 1,280 for B and a 16,384-byte bank stride, for 30,720 bytes of paired LDS. The selected images use 188 VGPRs and zero scalar spills, vector spills or private scratch in each build. The unrestricted HSS experiments report eight or five scalar spills with device LTO off or on. The existing grouped-single-split restriction removes the spills. The 16×192 case shares one A fragment across three B fragments and uses 49,280 B of LDS. Swapping the fragment direction reuses the same builders while allocating less LDS because the larger operand now uses A's smaller padding.

| B layout | Precision | Source indices | Original LDS | Verified selection |
| --- | --- | --- | ---: | --- |
| N | HHS | 75, 76 | 30,720 B | Catalog and named |
| K | HHS | 73 | 30,528 B | Catalog and named |
| N | HSS | 75, 76 | 30,720 B | Named grouped-single-split |
| K | HSS | 73 | 30,528 B | Named grouped-single-split |

All source cases use DepthU32, PGR2, WGM1/XCC1, scalar stores, one global and local split, null accumulation and source 1LDSBuffer 0. K/N row76 uses original A/B read widths 4/1. The others use 4/2. The selector verifies each source index, UID and exact read widths. HSS offers explicit GSU1-only named requests because the native host also accepts explicit split-count overrides.

The original and generated code objects match the 29 fields of the 144-byte v3 launch metadata and preload 11 words at offset zero. Raw CPU replay compares every original to LLVM with LTO on and off, packed and external records, tile and K edges, sparse groups, a prefix and malformed A/bias records. Each original and LLVM pair matches 145,572 D values and preserves 82,220 slots. Ordinary and both grouped GSU2 guard cases issue no buffer access under the restricted HSS launch mode. The ordinary guard preserves all 7,648 D slots and each grouped guard preserves 34,558 D slots, with all output and argument-workspace canaries intact. The unrestricted LLVM image triggers the ordinary-packet access detector.

The source pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and the original writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. The catalog paths use aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,HSS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize.

## Reproduce

    "$GENERATOR" --emit-k1-yaml "$PINNED_HHS" --output selected.s       --launch-abi standalone-v3 --solution-index "$INDEX"
    "$GENERATOR" --emit-config "k1-192x16-mfma16-hss-k-${B_AXIS}-depth32-grouped-single-split"       --target gfx942 --output hss.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL"       --gfx942-k1-fragmented 192x16 "$FORMAT" "$AXES" 32
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSS_HSACO" "$SYMBOL"       --gfx942-k1-grouped-single-split "$AXES" 192x16

Use B_AXIS n or k with AXES kn or kk. Use FORMAT hhs or hss for the relevant image. GPU latency remains unmeasured.
