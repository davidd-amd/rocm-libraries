# Four column fragments cover 16×256 on gfx942

The existing LLVM launch, fragment, reduction and output builders generate one 16×256 DepthU32 configuration for each of HHS, BBS and HSS. Twelve exact source rows tie those configurations to original writer captures. The pinned sample grows from 464 to 476 verified solutions. [Native and LLVM artifact hashes](gfx942-k1-four-column-fragments-native.tsv)

## How the tile is covered

The workgroup has 256 threads in four wave64s. Each wave owns one band of 64 output columns. It reuses its A fragment across four B fragments, each covering 16 columns. Every lane accumulates four results per fragment, for 16 results per lane and 4,096 unique output cells per workgroup. The shared traversal and output helpers compute the coordinates inside a tile as follows.

```text
wave = thread / 64
lane = thread % 64
row = lane % 16
column = 64 * wave + 16 * fragment + 4 * (lane / 16) + element
```

The lane check enumerated all four fragments and all four result elements. It found every output coordinate exactly once. The shared layout pads the two operand regions to 1,152 bytes for A and 20,480 for B. With a 32,768-byte bank stride the generated kernel occupies 54,400 bytes, leaving 11,136 below the 64 KiB limit. The validated gfx942 K1 geometry can therefore use scalar LDS staging through the public generator.

| Build or source | LDS | VGPRs |
| --- | ---: | ---: |
| Original MultipleBuffer rows | 17,536 B | 94 |
| Original raw-null HHS and HSS | 17,536 B | 78 and 74 |
| LLVM device LTO off | 54,400 B | 224 |
| LLVM device LTO on | 54,400 B | 188 |

Every tested native and LLVM code object declares zero private scratch bytes and zero SGPR and VGPR spills. The catalog test enforces that for the new generated profiles. Hardware timing remains unmeasured.

## Pinned comparisons

| Precision | MultipleBuffer source indices | Raw-null source index |
| --- | --- | --- |
| HHS | 1548, 1562, 1665, 1666, 1673 | 190 |
| BBS | 1104, 1118, 1221, 1222, 1229 | |
| HSS | | 190 |

The input files are `aquavanjaram_Cijk_Alik_Bjlk_{HHS,HSS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The native writer is pinned at `72b46468583fbf282b8b207e756133547aefc3ad`. The selector checks each UID, K/N layout, MFMA16, wave group `[1,4]`, per-wave tile `[1,4]`, single local and global split, prefetch 2, 2/8 source read widths, scalar stores and original one-bank setting. It checks the source register mode and cache flags for each row.

Every paired native and generated image matches all 29 fields of the 144-byte v3 packet and preloads 11 kernel argument words from offset zero. The MI300X replay uses WGM1 and XCC1 with launch words `0x00000001` and `0x4c010001`. Each row and LTO build matches 185,270 D values and preserves 149,402 untouched slots. Packed and external replay cover batched edges, K tails, sparse records, mixed epilogues and a workgroup prefix. Both routes detect the shifted A and missing bias records. The HHS 1665 and BBS 1221 controls passed before the ten remaining native images were captured and checked.

Set `FORMAT` to `hhs`, `hss` or `bbs` and use the corresponding pinned file and row from the table.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index "$INDEX"
"$GENERATOR" --emit-config "k1-16x256-mfma16-${FORMAT}-k-n-depth32" \
  --target gfx942 --output named.s
cmp selected.s named.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-fragmented 16x256 "$FORMAT" kn 32
```
