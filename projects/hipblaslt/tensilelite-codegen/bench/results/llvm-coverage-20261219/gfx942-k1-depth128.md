# gfx942 grouped K1 with DepthU128

Twelve pinned catalog solutions pass the original launch ABI and CPU correctness in both device LTO builds. The LLVM images report 220–370 VGPRs versus 73–137 in the original writer images. GPU timing remains open.

## Catalog and packet

Pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The four source catalogs are under `aquavanjaram/gfx942/FreeSize`. HSS uses FP32 C/D and HHS uses FP16 C/D. Both use FP16 A/B and FP32 accumulation.

| Packet | Catalog filename | Tiles and source rows | A/B layout | Global read widths |
| --- | --- | --- | --- | --- |
| Compact alpha/beta | `aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_GG_UserArgs.yaml` | 16×16/66, 32×16/68, 32×32/70 | A contiguous along M, B along K | 1/8 for 16×16, 8/8 otherwise |
| Bias, scale and activation | `aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` | 16×16/51, 32×16/53, 32×32/57 | A contiguous along K, B along N | 8/8 |

These rows share wave64 MFMA 16×16×16, 64/128/256 workitems by tile, source swap off, prefetch 2, GSU1, LocalSplitU1, no stagger, WorkGroupMapping 1, XCC 1, mapping group -1 and scalar global store width. The 16×16 compact sibling 67 uses A read width 8. Full siblings 52 and 54 use B read width 1. The source-width and SourceSwap checks keep those and other unverified variants outside the candidate.

The compact v3 kernarg has 104 bytes and 22 typed fields with 88-byte packed records. The full v3 kernarg has 144 bytes and 29 fields with 124-byte packed records. Both use 196-byte external records. The existing typed launch and epilogue layouts cover both HSS/HHS, including the C/D pointer value types. K1 reuses its shared scalar LDS staging and lane mapping.

## Verification

Writer pin `72b46468583fbf282b8b207e756133547aefc3ad`, rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The host build uses Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Generate once per device LTO setting. Compare normal catalog selection with independently named and repeated requests through assembly, object and linked image. Compare all original argument fields, metadata version, kernarg alignment/size, wave size and max workgroup size.

Use the same packed and external replay fixtures for original and LLVM linked images, plus K=127/128/129/255/256/257 cases. Original compact row 66 passed with standard CPU simulator allocations. The other original images passed after adding 32 contiguous guard bytes before and after each A/B allocation. The LLVM checks use standard allocations. The compact wrong-stride control supplies 124-byte records to the 88-byte decoder and must fail. The full epilogue checks a missing bias in the second record. Both check a shifted A pointer in the second record and WGM1/XCC1 with a seven-workgroup prefix.

The native selector accepts exactly the twelve rows from 3,084 entries in the four catalogs. All 124 prior grouped outputs match their baseline assembly byte for byte, including 24 gfx90a controls per LTO build. All four focused K1 CTests pass per build. The 24 generated images check 1,547,896 D values and preserve 3,076,064 padding slots. Named requests also reject gfx90a, K0, 16×32 tiles, BF16 C/D and incompatible operand layouts for the DepthU128 option.

| Tile | Writer LDS bytes, compact/full | LLVM LDS bytes | Writer VGPR metadata, compact/full | LLVM VGPR metadata across both routes and LTO builds |
| --- | --- | ---: | --- | --- |
| 16×16 | 25,600 / 25,600 | 25,856 | 137 / 93 | 296–370 |
| 32×16 | 29,696 / 30,208 | 30,208 | 83 / 83 | 292–304 |
| 32×32 | 50,688 / 50,688 | 51,712 | 73 / 73 | 220–228 |

Every image reports zero fixed private bytes. The [evidence table](gfx942-k1-depth128.tsv) records the original and generated hashes and the numerical checks per image.

## Reproduction

Set `GENERATOR` to the desired build, `CATALOG` to the pinned compact HHS YAML, and `LLVM_BIN` to the pinned SDK bin directory.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --launch-abi standalone-v3-104 --solution-index 68 --output catalog.s
"$GENERATOR" --emit-config k1-32x16-mfma16-hhs-compact --target gfx942 --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
"$LLVM_BIN/llvm-readobj" --notes catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-compact f16 a-free-b-k 32x16
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The checked-in replay command runs the shared fixture. The K boundary checks and the full-epilogue WGM1 prefix check were added to the same runner functions in scratch.
