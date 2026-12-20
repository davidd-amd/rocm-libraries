# Eight more four-fragment gfx942 grouped rows

The 16×256 DepthU32 K/K requests and the 48×256 DepthU32 requests reuse the existing LLVM launch decoder, LDS staging, MFMA16 reduction and output builders. Seven typed configurations cover eight pinned rows. The catalog and named paths emit the same assembly. [Native and LLVM artifact receipts](gfx942-k1-residual-four-fragments-native.tsv)

## Geometry and resource checks

Each workgroup has four wave64s. A wave covers 64 columns using four B fragments, and a lane has four output values in each fragment. For the 48×256 case, the same wave also traverses three A fragments, each covering 16 rows. With row fragment `fr`, column fragment `fc` and element `e`, the existing code emits these coordinates within a tile.

```text
row = 16 * fr + lane % 16
column = 64 * wave + 16 * fc + 4 * (lane / 16) + e
```

Independent enumeration found all 12,288 output coordinates once, or 48 values per lane. It also covered the 4,096 coordinates of the 16×256 K/K tile. Paired LDS allocation for 48×256 is 56,576 bytes, leaving 8,960 bytes within the 64 KiB limit. The validator permits scalar staging for these exact gfx942 K1 DepthU32 geometries. The shared reduction and output fragment packing are unchanged.

| Tile and B layout | Native LDS | Native VGPRs | LLVM LDS | LLVM VGPRs with device LTO off / on |
| --- | ---: | ---: | ---: | ---: |
| 16×256 K/K | 18,560 B | 74–78 | 54,400 B | 224 / 188 |
| 48×256 K/N | 19,712 B | 78–130 | 56,576 B | 316 / 280 |
| 48×256 K/K | 20,736 B | 78–82 | 56,576 B | 316 / 284 |

Generated code objects report zero private scratch bytes and zero SGPR and VGPR spills. The higher LLVM resource use is a reason to compare these variants on an MI300X before drawing a performance conclusion.

## Pinned comparisons

| Tile | B layout | HHS row IDs | HSS row IDs | BBS row IDs |
| --- | --- | --- | --- | --- |
| 16×256 | K | 184 | 184 | |
| 48×256 | N | 192, 1670 | 192 | 1226 |
| 48×256 | K | 186 | 186 | |

The source files are `aquavanjaram_Cijk_Alik_{Bjlk,Bljk}_{HHS,HSS,BBS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Use `Bjlk` for K/N and `Bljk` for K/K. The original writer is pinned at `72b46468583fbf282b8b207e756133547aefc3ad`. The selector validates the source row UID, wave and tile geometry, two-block prefetch, DepthU32, read widths 2/8 for K/N and 2/4 for K/K, scalar stores, original one-bank mode, local and global split 1 and WGM1/XCC1.

The paired comparison covers packed and external arguments, all 29 fields of the 144-byte v3 packet and 11 preloaded words at offset zero, M/N edges and K tails, a bounded workgroup prefix, sparse grouped records, and malformed A and bias records. CPU replay runs the pinned writer and the generated code in both device LTO modes. Each 16×256 comparison checks 185,270 D values and 149,402 untouched slots. Each 48×256 comparison checks 524,472 D values and 139,160 untouched slots. The test suite checks exact YAML-to-named assembly, repeated objects, resources, and invalid source and ABI choices.

```sh
"$GENERATOR" --emit-k1-yaml "$PINNED_CATALOG" --output selected.s \
  --launch-abi standalone-v3 --solution-index "$INDEX"
"$GENERATOR" --emit-config "k1-${TILE}-mfma16-${FORMAT}-k-${B_AXIS}-depth32" \
  --target gfx942 --output named.s
cmp selected.s named.s
TL_ROCJITSU_CHECK_BUFFERS=1 "$REPLAY" "$GFX942_PROFILE" "$HSACO" "$SYMBOL" \
  --gfx942-k1-fragmented "$TILE" "$FORMAT" "$AXES" 32
```

Use `TILE=16x256` or `48x256`, `FORMAT=hhs`, `hss` or `bbs`, and `B_AXIS=n` or `k` with matching `AXES=kn` or `kk`.
