# gfx942 grouped K1 with 64×16 and 16×64 tiles

Sixteen catalog solutions pass their original launch ABI and independent CPU correctness in both device LTO builds. The LLVM images use 84–144 VGPRs versus 32–47 in the original writer. GPU timing remains open.

## Configuration

The same MFMA16 reduction and output builders cover two additional four-wave tile geometries on gfx942 through configuration. Each uses FP16 A/B and FP32 accumulation. HSS uses FP32 C/D and HHS uses FP16 C/D.

| Source configuration | 64×16 DepthU32 | 64×16 DepthU64 | 16×64 DepthU32 | 16×64 DepthU64 |
| --- | --- | --- | --- | --- |
| Compact, A along M / B along K | row 3, reads 8/2 | row 36, reads 8/4 | row 7, reads 1/4 | row 40, reads 1/8 |
| Full epilogue, A along K / B along N | row 4, reads 4/2 | row 31, reads 8/4 | row 10, reads 2/8 | row 37, reads 4/8 |

Catalog pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The two precisions use `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_GG_UserArgs.yaml` for the compact packet and `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` for the full packet. All 16 rows use wave64 MFMA 16×16×16 and 256 workitems. The 64×16 source workgroup is [64,4,1] with wave group [4,1]. The 16×64 source workgroup is [16,16,1] with wave group [1,4]. The source has prefetch 2, GSU1, LocalSplitU1, WGM1/XCC1, no stagger, source swap off and scalar output stores. The width checks exclude full 64×16 siblings 5 and 32 with B read width 1, and compact 16×64 siblings 8 and 41 with A read width 2 or 4. DepthU128 stays gated for both shapes. Its nearest exact candidates are full rows 55 and 59 and compact rows 69 and 72.

The v3 launch ABI is shared with the admitted smaller shapes. The compact route uses 104 kernel argument bytes, 22 typed fields and 88-byte packed records. The full route uses 144 bytes, 29 typed fields and 124-byte packed records. Both use 196-byte external records. The named full HHS requests select FP16 D/C pointer metadata at byte offsets 72 and 80 of the kernel argument packet.

## Verification

Rebuild the original writer at `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Build the standalone LLVM generator with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, once per device LTO mode. Run native selection and independently named and repeated generation. Compare the complete assembly, object and linked image. Compare every original argument field and the dispatch dimensions and validate the code object as gfx942.

Run the shared rocJitsu packed and external fixtures against independent CPU results, adding 65×17, 17×65, 67×66 and 66×65 workloads to cross the 64-element boundaries in each direction. The packet tests include WGM1/XCC1 with a seven-workgroup prefix. Both routes reject the shifted A pointer. The compact fixture rejects an incorrect packed-record stride and the full fixture detects missing bias.

The selector admits exactly these 16 additions from 3,084 inspected catalog entries. All 148 prior grouped assembly comparisons stay byte-identical and all four focused grouped CTests pass in each build. The 32 distinct LLVM images compare 2,758,848 D values and preserve 4,054,432 padding slots. Eight original images use ordinary buffers in the simulator. The other eight pass with 32 contiguous bytes before and after each A/B allocation. All LLVM images use ordinary buffers and report zero fixed private bytes.

| Tile / DepthU | Writer LDS bytes | LLVM LDS bytes | Writer VGPRs | LLVM VGPRs |
| --- | --- | ---: | --- | --- |
| 64×16 / 32 | 13,632–13,824 | 13,824 | 32–47 | 84–88 |
| 16×64 / 32 | 13,696–13,824 | 14,464 | 32–47 | 84–92 |
| 64×16 / 64 | 27,392–28,928 | 27,648 | 42–47 | 140–144 |
| 16×64 / 64 | 27,392–28,928 | 28,800 | 43–47 | 140–144 |

The [evidence table](gfx942-k1-wide.tsv) records exact source, assembly, object and linked-image hashes for each case.

## Reproduce a full HHS record

Set `GENERATOR` to your LTO build, `CATALOG` to the pinned full HHS YAML and `LLVM_BIN` to the SDK bin directory.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --launch-abi standalone-v3 --solution-index 37 --output catalog.s
"$GENERATOR" --emit-config k1-16x64-mfma16 --target gfx942 --output named.s --depth-u 64 --cd-format f16
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --k1-operand-layout gfx942 default 16x64 f16 f16
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The checked-in runner command runs the shared fixture. The evidence run adds the four boundary examples and the explicit full-packet WGM1/XCC1 prefix to the same runner functions in scratch.
