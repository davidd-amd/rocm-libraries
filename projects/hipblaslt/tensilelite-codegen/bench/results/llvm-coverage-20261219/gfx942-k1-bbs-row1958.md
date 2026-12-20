# gfx942 BF16 grouped K1 at DepthU128

One pinned BBS catalog row now selects the standalone LLVM generator. Both device LTO builds assemble, preserve the original launch ABI and match independent CPU output on the packed and external routes. The recipe retains the existing MFMA16, LDS, grouped argument routing and narrow-output builders.

## Source contract

Row 1958, UID `0uR2vqgsDkaF`, comes from `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at ROCm Libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its tile is 32×16 at DepthU128 with 128 workitems, wave64, prefetch 2, GSU1 and WGM1/XCC1. A and B are contiguous along K. The kernel accumulates in FP32, reads and writes BF16 C/D, and supports FP32 and BF16 D bias. Its launch packet has 29 fields, 144 bytes and v3 metadata. It uses 124-byte packed records or 196-byte external records.

`_GlobalAccumulation: MultipleBuffer` appears in the source even though `GlobalSplitU: 1`. In the pinned `projects/hipblaslt/tensilelite/src/ContractionSolution.cpp`, `calculateAutoGSU` returns the compiled GSU of 1. `singleCallArgs` substitutes workspace for C/D only at GSU above 1, and both `solveGroupedGemm` and `solveGroupedGemmGPU` append a converter only at GSU above 1. The standalone selector admits this compiled field for the exact row and requires GSU1. The selected kernel also uses the existing runtime split-count guard for direct narrow C/D. A GSU2 packet preserved all D and record bytes in both routes and LTO builds. The simulator's positive-access observer saw no issued accesses for that rejected packet.

## Proof

Compare the original writer built from `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The pinned native HSACO SHA-256 is `84b772e1cba7b16d0d554420beaadf93b56337d782a377c1c21b657df6d5cf46`. Build the standalone generator with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e` in both device LTO modes.

All 29 native metadata fields match, including A/B/D/C BF16 pointers at byte offsets 32/40/72/80 and the bias type selector at byte 120. YAML selection, named configuration and repeated generation produce identical assembly, ELF object and linked image within each build.

The original and both LLVM images pass eight CPU replay groups each with ordinary allocations. Each run verifies 31,270 GEMM D values, 87,722 padding slots, the D allocation guards and the unchanged argument records. Fixtures cover BF16 and FP32 D bias, scaling, activation, K=0, α=0, tile edges, batch strides and K boundaries at 127/128/129 and 255/256/257. The seven-workgroup prefix checks routing. Shifted A and missing bias controls fail only the intended record in both routes.

The older FP16 mixed-epilogue test sends selector 4 on half-precision bias records. It reported a numerical difference on the original BBS image. This row advertises selectors 0 and 7. The typed replay fixture uses those selectors and uploads the matching FP32 or BF16 bias bytes.

| Image | LDS bytes | VGPR metadata count |
| --- | ---: | ---: |
| Original writer | 13,824 | 67 |
| LLVM, LTO off | 30,208 | 292 |
| LLVM, LTO on | 30,208 | 303 |

Both LTO builds admit exactly one new row in the 16,659-row catalog census and preserve all 204 earlier assembly comparisons, including the 26 read-width additions. The gfx942 linked kernel and catalog suites pass in both modes. The row rejects a compact packet before emitting assembly. The named K0, 16×16 control, gfx942 K1 and gfx90a 32×32 K1 keep their previous bytes in both builds. The previous HSS replay log is byte-identical with the new fixture helper.

All three images report zero fixed private bytes. GPU correctness and performance remain open. [Artifact and replay receipts](gfx942-k1-bbs-row1958.tsv)

## Reproduce

Set `GENERATOR` to either LTO build, `CATALOG` to the pinned BBS YAML and `LLVM_BIN` to the pinned ROCm LLVM tools.

```sh
"$GENERATOR" --inspect-k1-yaml "$CATALOG"
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output catalog.s \
  --launch-abi standalone-v3 --solution-index 1958
"$GENERATOR" --emit-config k1-32x16-mfma16-bbs --target gfx942 --output named.s
cmp catalog.s named.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj catalog.s -o catalog.o
"$LLVM_BIN/ld.lld" -shared --no-undefined catalog.o -o catalog.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' catalog.s)
TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" catalog.hsaco \
  "$symbol" --gfx942-k1-bbs-row1958
```
