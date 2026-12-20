# gfx942 grouped HSS and HHS with DepthU64

Three tile shapes now share the full-epilogue K1 builders on gfx942, covering six exact catalog solutions. The original writer and all 12 LLVM images pass linked CPU correctness and launch checks. The LLVM images use 124–200 VGPRs versus 44–49 for the original writer. GPU timing remains open.

## Source and launch contract

- Catalog pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Rows 27, 29 and 33 in each `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` file cover tiles 16×16, 32×16 and 32×32 with 64, 128 and 256 workitems. Both inputs are FP16. A is contiguous along K and B is contiguous along N. Accumulation is FP32 and C/D are FP32 for HSS and FP16 for HHS.
- The source schedule uses MFMA 16×16×16, prefetch 2, DepthU64, GSU1, LocalSplitU1, SourceSwap false, no stagger, WGM1, XCC1 and mapping group -1. Source global read widths are A/B 8/8 and global store width is 1. Geometry siblings 28 and 30 use B width 1 and remain outside the cohort.
- v3 uses 144 kernel argument bytes, 29 typed fields, 124-byte packed records and 196-byte external records. D and C are at byte 72 and 80 of the kernel argument packet. HHS reuses the existing FP16 launch layout for those pointers. Scale vector, D bias, beta and activation use the full epilogue route. The HSS writer sets `BetaOnlyUseBias` and the HHS writer clears it.

## Checks

- Original writer pin `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`, targeting gfx942. Build the LLVM generator with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, once per device LTO setting.
- Inspect both complete source files. From 2,164 rows, the candidate adds only 27, 29 and 33 in each file. Compact inspector JSON is byte-identical. Assembly for all 112 previously admitted grouped comparisons is unchanged across both builds, covering 24 gfx90a, 20 full gfx942 and 12 compact gfx942 rows per build.
- Within each device LTO build, native catalog selection, named request, and a repeated named request generate identical assembly, relocatable objects and linked images. Compare all 29 metadata fields, metadata version, argument bytes and alignment, wavefront size and workgroup limit with the original writer.
- The same tests replay the packed and external routes in rocJitsu against a CPU GEMM oracle. Each image passes 14 positive cases, including odd strides and tails, a mixed-epilogue 129-record bundle, and WGM1/XCC1 with a prefix of seven workgroups. Four fault checks detect a shifted A pointer or missing bias in the second record only. The LLVM runs compare 736,368 D values and preserve 1,945,776 padding slots in total. All six original images fail the simulator allocation guard with regular A/B allocations and pass after adding 32 bytes of contiguous padding before and after each A/B allocation. The LLVM runs pass with regular allocations.
- Four focused grouped kernel and catalog CTests pass in each build.

| Tile | Writer LDS bytes | LLVM LDS bytes | Writer VGPRs, HSS/HHS | LLVM VGPRs, LTO off/on |
| --- | ---: | ---: | --- | --- |
| 16×16 | 13,056 | 12,928 | 49 / 49 | 200 / 172 |
| 32×16 | 15,616 | 15,104 | 44 / 47 | 160 / 164 |
| 32×32 | 25,856 | 25,856 | 44 / 47 | 124 / 128 |

## Reproduce an HHS row

Set `GENERATOR` to the LTO build being checked, `CATALOG` to the pinned HHS YAML and `LLVM_BIN` to the toolchain bin directory.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --launch-abi standalone-v3 --solution-index 29 --output catalog.s
"$GENERATOR" --emit-config k1-32x16-mfma16 --target gfx942 --output named.s --depth-u 64 --cd-format f16
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
"$LLVM_BIN/llvm-readobj" --notes catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --k1-operand-layout gfx942 default 32x16 f16 f16
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The checked-in runner command covers the shared fixture. The evidence run adds the explicit WGM1/XCC1 prefix fixture to the same helper in scratch.
