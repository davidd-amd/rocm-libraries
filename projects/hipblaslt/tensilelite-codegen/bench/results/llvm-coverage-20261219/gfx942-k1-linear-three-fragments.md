# gfx942 grouped MFMA16 with four waves in a line

The shared builders generate 12 spill-free solutions for 48×64 DepthU32, 48×64 DepthU64 and 64×48 DepthU32. Each profile supports the same packed and external launch contracts as its original writer. All 12 use the default launch configuration. [Native and LLVM object receipts](gfx942-k1-linear-three-fragments-native.tsv)

## Source and LDS contract

Each configuration uses four wave64s, PGR2, WGM1/XCC1, GSU1/LSU1 and scalar stores. The source rows specify null accumulation and zero non-temporal hints. HHS and HSS share the row indices below, with separate source UIDs and FP16 or FP32 output respectively.

| Tile and DepthU | Wave group and WorkGroup | Layout | Row | Source reads A/B | Native LDS banks, B pad interval, allocation | LLVM paired LDS |
| --- | --- | --- | ---: | --- | --- | ---: |
| 48×64 D32 | [1,4], [16,16,1] | K/N | 95 | 2/8 | 2, 512 B, 15,872 B | 24,832 B |
| 48×64 D32 | [1,4], [16,16,1] | K/K | 89 | 2/4 | 2, 128 B, 15,872 B | 24,832 B |
| 48×64 D64 | [1,4], [16,16,1] | K/N | 265 | 4/8 | 2, 1,024 B, 32,512 B | 49,536 B |
| 48×64 D64 | [1,4], [16,16,1] | K/K | 251 | 4/8 | 1, 128 B, 17,920 B | 49,536 B |
| 64×48 D32 | [4,1], [64,4,1] | K/N | 89 | 4/2 | 2, 384 B, 15,872 B | 16,384 B |
| 64×48 D32 | [4,1], [64,4,1] | K/K | 83 | 4/2 | 2, 128 B, 15,808 B | 16,384 B |

A 48×64 group has four 48×16 wave tiles, with three row fragments in each wave. A 64×48 group has four 16×48 wave tiles, with three column fragments in each wave. Independent enumeration covers 3,072 coordinates exactly once in either shape, 12 per lane.

The original uses a 128 B A pad interval. LLVM uses 128 B intervals for both operands. At 48×64 D32 it allocates 3,328 B for A, 5,120 B for B and a 16,384 B bank stride. At 48×64 D64 the corresponding values are 6,528 B, 10,240 B and 32,768 B. At 64×48 D32 they are 4,352 B, 3,840 B and 8,192 B. LLVM reports 128–132 VGPRs at 48×64 D32, 204–208 at 48×64 D64 and 164–168 at 64×48 D32. All have zero scalar spills, vector spills and private bytes.

## CPU correctness

Both device LTO modes match the original 144-byte v3 layouts across all 29 ordered fields. Both preload 11 words at offset zero. Each 48×64 original and replacement pair matches 141,288 D values and preserves 95,336 untouched slots. Each 64×48 pair matches 141,544 D values and preserves 90,856 untouched slots. The checks cover edges, grouped prefixes, sparse records, workspace and malformed A and bias records.

Catalog inspection across 16,659 pinned entries increases from 511 to 523 accepted rows in each device LTO mode. All 1,022 prior catalog assembly comparisons and all 16 prior restricted named comparisons match their hashes. The 24 new named and YAML assemblies match the tested probe bytes, repeat across runs and reject compact v3 and universal v2 requests before writing output.

The source pin is e5f73a02845b4d3458fb4cf7c590de2e0357948c and the original writer pin is 72b46468583fbf282b8b207e756133547aefc3ad. The source inputs are the K/N and K/K HHS and HSS aquavanjaram FreeSize files under projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize.

## 64×48 DepthU64 resource limit

The K/N row 259 and K/K row 245 remain unselected for HHS and HSS. Their originals use a single LDS bank. The K/N object allocates 16,640 B and pads B every 768 B. The K/K object allocates 17,920 B and pads B every 128 B. LLVM's paired 32,768 B and single-bank 16,384 B builds both report scalar spills. Across both policies and LTO modes, the spill counts stay between 5 and 112, including the explicit grouped-single-split controls. The one-bank build uses 252 VGPRs. The sixteen unrestricted one- and two-bank combinations also match the original CPU replay. The scalar DepthU64 names and YAML selectors reject these profiles before writing output. A separately named HHS K/K comparison uses paired one-bank staging to remove the spills and keeps YAML admission closed. [Row 245 paired LDS](gfx942-k1-row245-paired-lds.md) [DepthU64 resource results](gfx942-k1-linear-three-fragments-depth64-resources.tsv)

## Reproduce

Run `ctest --test-dir "$BUILD" -R '^llvm-k1-gfx942-catalog$' --output-on-failure` for device LTO off and on.

    "$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --target gfx942 --output selected.s \
        --solution-index "$ROW" --launch-abi standalone-v3
    "$GENERATOR" --emit-config "k1-${TILE}-mfma16-${FORMAT}-k-${B_AXIS}-depth${DEPTH}" \
        --target gfx942 --output named.s
    TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
        --gfx942-k1-fragmented "$TILE" "$FORMAT" "$AXES" "$DEPTH"

Use tile 48x64 with depth 32 or 64, or tile 64x48 with depth 32. Format is hhs or hss, B_AXIS is n or k, and AXES is kn or kk. GPU timing remains unmeasured.
