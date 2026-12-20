# Guarded 128-bit A loads for gfx90a grouped K1

The opt-in staging path supports the pinned gfx90a 32×32 HSS row with 128-bit A loads and scalar B. Aligned and fallback paths pass both packed and external CPU checks in both device LTO builds. GPU timing remains open.

## Source and configuration

The baseline is row 2 of `aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` at catalog pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, catalog SHA-256 `8bbceb0cc1f80d9186b8029023e51645d410de1f08fad2ad87d5bb100c5aec30`. The saved original comes from writer `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Its HSACO SHA-256 is `72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366`.

The source uses 32×32, wave64 MFMA 16×16×16, 256 workitems, DepthU32, prefetch 2, GSU1, source swap on, no stagger, WGM8 and XCC1. A and B are contiguous along K. Source global read widths are 4/4. The register128 option keeps FP16 A/B, FP32 C/D and accumulation, the 144-byte full packet and ordinary padded LDS layout. The A-wide request distributes 128 complete eight-element A groups to 128 of its 256 workitems using the existing active-lane guard. Consecutive B columns in LDS have strided global addresses in this layout, so B uses the existing scalar load and placement.

The native 110CU A-K/B-N HSS catalog uses 64×64 MFMA32×32×8, requiring a separate grouped reduction configuration. This experiment covers the existing 32×32 source and request.

## Verification

Build standalone LLVM with host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, once per device LTO setting. Native YAML and named scalar generation agree byte-for-byte. The guarded request repeats exactly through assembly, object and HSACO. Both LLVM arms preserve the original's 29 typed metadata fields, 144-byte segment size, alignment, wave64 and workgroup limit. Both run 124-byte packed or 196-byte external records. Original and LLVM directed numerical replays agree with the independent CPU oracle using the source WGM8/XCC1 word.

| Directed case | Executed 128-bit A / B lane loads in each route |
| --- | ---: |
| Aligned 32×32×32 | 128 / 0 |
| Aligned 32×32×64, two batches | 512 / 0 |
| Odd B stride or B base shifted by one FP16 element | 256 / 0 |
| Odd A stride or A base shifted by one FP16 element | 0 / 0 |
| Aligned row strides, K=33 | 0 / 0 |
| Aligned M or N edge with K=64 | 0 / 0 |

Each image matches 20,352 output values and preserves 4,946 padding slots in the 18 directed route checks. The bounds guard checks memory accesses in the simulated allocations. Shifted-A and missing-bias grouped control packets fail only the changed record. The named request rejects unsupported layout, precision and DepthU64. The branch guard tests A alignment because B is scalar. Both builds preserve all 196 previously admitted grouped assembly comparisons and 14 additional comparisons covering the prior gfx942 wide opt-in, K0 and Stream-K. All four focused K1 CTests pass in each build.

| Device LTO | Profile | Static x4 global load sites | Static scalar FP16 global load sites | Static wait sites | Metadata VGPRs / SGPRs |
| --- | --- | ---: | ---: | ---: | --- |
| Off | Scalar | 0 | 25 | 21 | 76 / 66 |
| Off | A-wide | 3 | 37 | 32 | 72 / 73 |
| On | Scalar | 0 | 25 | 21 | 76 / 69 |
| On | A-wide | 3 | 37 | 32 | 76 / 80 |

The four LLVM descriptors retain next-free VGPR 81, fixed LDS 12,928 bytes and no private bytes. Original metadata reports 24 VGPRs, 70 SGPRs and 12,544 fixed LDS bytes. These are static differences across the full assembly, including the fallback branch. [Exact artifact hashes](gfx90a-k1-register128.tsv)

## Reproduce

```sh
"$GENERATOR" --emit-k1-yaml "$CATALOG" --output scalar.s --launch-abi standalone-v3 --solution-index 2
"$GENERATOR" --emit-config k1-32x32-mfma16 --target gfx90a --output wide.s \
  --operand-layout b-k --lds-copy register128
for arm in scalar wide; do
  "$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj "$arm.s" -o "$arm.o"
  "$LLVM_BIN/ld.lld" -shared --no-undefined "$arm.o" -o "$arm.hsaco"
  symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' "$arm.s")
  TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX90A_PROFILE" "$arm.hsaco" \
    "$symbol" --k1-operand-layout gfx90a b-k 32x32 f16 f32
done
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The normal replay command covers shared numerical and fault fixtures. The lane counts above come from the scratch `--gfx90a-k1-staging-probe` replay.
