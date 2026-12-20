# gfx942 grouped DepthU32 across two tile orientations

The existing MFMA16 builders generate eight spill-free DepthU32 solutions across 96×32 and 32×96 tiles. Both packed and external launch routes agree with the original writers. All eight use the default launch configuration. [Native and LLVM object receipts](gfx942-k1-rotated-three-fragments-native.tsv)

## Source rows and LDS

Both orientations use four wave64s, WorkGroup [32,8,1], PGR2, WGM1/XCC1, GSU1/LSU1, scalar stores and 4/4 original A/B read widths. The source uses two LDS banks, null accumulation mode, and no non-temporal hints. HHS writes FP16, while HSS writes FP32.

| Tile | Layout | HHS and HSS row index | Native B pad interval | Native LDS | LLVM LDS | LLVM VGPRs |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 96×32 | K/N | 81 | 256 B | 25,216 B | 25,472 B | 140–144 |
| 96×32 | K/K | 77 | 128 B | 25,088 B | 25,472 B | 140–144 |
| 32×96 | K/N | 113 | 768 B | 24,960 B | 26,240 B | 192 |
| 32×96 | K/K | 107 | 128 B | 25,088 B | 26,240 B | 192 |

Original A padding occurs every 128 B. The shared LLVM builder uses 128 B intervals on both operands and a 16,384 B stride between banks. In 96×32 it allocates 6,528 B for A and 2,560 B for B per bank. In 32×96 it allocates 2,176 B for A and 7,680 B for B per bank. Both orientations have 3,072 distinct output coordinates, 12 per lane. The four 48×16 wave tiles rotate to four 16×48 wave tiles.

The original files are the K/N and K/K HHS and HSS aquavanjaram FreeSize YAMLs under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize. The catalog pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and the writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. Unique source IDs and file hashes appear in the receipts.

## CPU verification

Both LTO modes match all 29 ordered fields of the original 144-byte v3 packet and preload 11 words from offset zero. Each 96×32 check covers 143,160 D values and 85,656 untouched slots. Each 32×96 check covers 142,136 D values and 103,576 untouched slots. Both include uneven dimensions, grouped prefixes, sparse records and input and bias fault controls. The objects report zero scalar spills, vector spills and private bytes.

Catalog inspection across 16,659 pinned source rows increases from 503 to 511 accepted entries in each device LTO mode. All 1,006 prior catalog assembly comparisons and all 16 prior restricted named comparisons match their recorded hashes. All 16 new named and YAML assemblies match the tested probe bytes, repeat across runs and reject compact v3 and universal v2 requests before writing output.

## DepthU64 boundary

The four rotated 32×96 DepthU64 sources retain their previous catalog status. K/N HHS and HSS use row 283 and allocate 17,664 B of native LDS with B padding every 1,536 B. K/K HHS and HSS use row 269 and allocate 20,480 B with B padding every 128 B. The source uses one LDS bank. All 32 tested default and explicit single-split LLVM configurations spilled 2–56 scalar registers, with either 52,480 B paired LDS or 19,712 B single-bank LDS. Another 32 single-bank controls reduced prefetch to zero or one. They used 252–264 VGPRs and still spilled 3–64 scalar registers. Keeping 32-element physical staging for logical DepthU64 would require preserving logical split ownership and stagger traversal across both physical substages. The existing smaller staging option scales queued/static ranges, while ordinary K1 uses its full logical DepthU for split planning. [DepthU64 resource measurements](gfx942-k1-rotated-three-fragments-depth64-resources.tsv)

## Reproduce

Run `ctest --test-dir "$BUILD" -R '^llvm-k1-gfx942-catalog$' --output-on-failure` for device LTO off and on.

    "$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --target gfx942 --output selected.s \
        --solution-index "$ROW" --launch-abi standalone-v3
    "$GENERATOR" --emit-config "k1-${TILE}-mfma16-${FORMAT}-k-${B_AXIS}-depth32" \
        --target gfx942 --output named.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
        --gfx942-k1-fragmented "$TILE" "$FORMAT" "$AXES" 32

The accepted TILE values are 96x32 and 32x96. FORMAT is hhs or hss, AXES is kn or kk, and B_AXIS is n or k. GPU timing remains unmeasured.
