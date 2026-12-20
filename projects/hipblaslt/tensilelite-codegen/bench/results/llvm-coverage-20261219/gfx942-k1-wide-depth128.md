# gfx942 rectangular grouped K1 with DepthU128

Eight catalog solutions pass the original launch ABI and independent packed/external CPU checks in both device LTO builds. LLVM uses 256–268 VGPRs versus 78–79 in the writer images, measured from object metadata. GPU timing remains open.

## Configuration

The same MFMA16 reduction, lane mapping and output builders support eight more pinned catalog rows at DepthU128. The patch changes the source-width and depth checks. Existing named requests and both launch packet types carry the new configurations.

| Source family | 64×16 row and A/B read widths | 16×64 row and A/B read widths |
| --- | --- | --- |
| Compact alpha/beta, A contiguous along M and B along K | 69, 8/8 | 72, 1/8 |
| Full epilogue, A contiguous along K and B along N | 55, 8/8 | 59, 8/8 |

Catalog pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Each row appears in the HSS and HHS versions of `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_GG_UserArgs.yaml` for compact and `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` for full. Inputs are FP16, accumulation is FP32 and C/D are FP32 for HSS and FP16 for HHS.

These are 256-workitem wave64 MFMA 16×16×16 kernels. They retain prefetch 2, GSU1, LocalSplitU1, WGM1/XCC1, scalar global output stores, source swap off and no stagger. The compact 16×64 sibling at index 73 uses A read width 8. The full 64×16 sibling at index 56 uses B read width 1. Both remain gated. The compact v3 packet has 104 bytes, 22 fields and 88-byte packed records. The full packet has 144 bytes, 29 fields and 124-byte packed records. Both routes use 196-byte external records.

## Verification

Generate original writer assembly from `72b46468583fbf282b8b207e756133547aefc3ad` using rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Run the standalone LLVM generator in both device LTO builds compiled with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Assemble and link the original, then compare native catalog, named and repeated LLVM requests through assembly, relocatable object and linked-image bytes. Verify every launch metadata field, dispatch dimensions, wave64 and packet alignment against the original.

Replay original and generated objects against the independent CPU oracle, including packed and external records, WGM1/XCC1 and the seven-workgroup prefix. The directed cases cross M/N tile boundaries at K=127, 128 and 129 and cover K=255, 256 and 257. The packed controls detect an incorrect record stride. Both packet families detect an offset A pointer and the full fixture detects a missing bias.

The 16 LLVM images compare 1,453,984 D values and preserve 2,061,072 padding slots. Both original compact 16×64 images pass with standard allocations. The other six originals pass the simulator guard after adding 32 contiguous bytes on both sides of each A/B allocation. All LLVM images pass with standard allocations.

| Tile | Writer LDS bytes by packet | LLVM LDS bytes | Writer VGPR metadata | LLVM VGPR metadata |
| --- | --- | ---: | --- | --- |
| 64×16 | 54,272 compact / 55,808 full | 55,296 | 78 | 256–268 |
| 16×64 | 55,808 compact / 54,272 full | 57,600 | 79 compact / 78 full | 260–266 |

Every image reports zero fixed private bytes. Both builds add only the eight intended rows from the 3,084-row catalog census. All 180 prior grouped assembly comparisons stay byte-identical, and all four focused CTests pass per LTO build. Per-image hashes and check totals are in the [evidence table](gfx942-k1-wide-depth128.tsv).

## Staging experiment

The grouped selector chooses scalar A/B staging for K1 at every depth, including DepthU32. The pinned 64×16 compact HSS writer has six static `buffer_load_dwordx4` instructions at DepthU32 and 22 at DepthU128. The two LTO-off LLVM kernels contain zero such wide loads and 30 or 120 static `global_load_ushort` instructions respectively. These counts describe the whole assembly, including separate paths for edges and tails.

An opt-in wider staging variant can reuse the alignment and tail tests before hardware is available. A DepthU32 pilot needs to expose the staging choice for K1. Deep staging additionally requires extending the current scalar-only reduction guard above DepthU32. Keep the packed and external ABI, then compare the original writer, LLVM scalar and guarded wide loads on the same gfx942 GPU, with aligned and odd-stride workloads and both short and long K. GPU timings and, where available, wait and occupancy counters would decide a default. Instruction counts alone leave that decision open.

## Reproduce compact HHS row 69

Set `GENERATOR` to your LTO build, `CATALOG` to the pinned compact HHS YAML, and `LLVM_BIN` to the pinned SDK bin directory.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --launch-abi standalone-v3-104 --solution-index 69 --output catalog.s
"$GENERATOR" --emit-config k1-64x16-mfma16-hhs-compact --target gfx942 --output named.s --depth-u 128
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-compact f16 a-free-b-k 64x16
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The checked-in replay command runs shared fixtures. The depth-boundary and full-packet WGM1 prefixed cases were added to those runner functions in scratch.
