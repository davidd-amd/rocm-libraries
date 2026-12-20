# Guarded 128-bit operand loads for gfx942 grouped K1

The gfx942 16×16 HSS kernel now has an opt-in 128-bit staging experiment. In both device LTO builds the wider loads execute on aligned full tiles and the scalar path handles shifts, odd strides, edge tiles and K tails. GPU timing remains open.

## Code and launch contract

`generator-llvm-ordinary --emit-config k1 --target gfx942 --output wide.s --lds-copy register128` selects the candidate. It keeps FP16 A/B, FP32 accumulation and C/D, DepthU32, MFMA16, prefetch 2, and the A-K/B-N layout. Kernel developers pass the existing typed `lds_operand_copy::register_128` configuration setting. The C++ generator reuses the existing aligned-load eligibility check, vector load/publish and scalar fallback. The variant keeps the same two-bank padded LDS layout and launch ABI.

The source reference is HSS row 0 in `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` from `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original writer pin is `72b46468583fbf282b8b207e756133547aefc3ad`, rocisa pin `507324fffa540b53e9e2d4da45ddce57742c5417`, and writer HSACO SHA-256 `df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602`. Both LLVM arms match all 29 original v3 fields, 144 kernarg bytes, argument alignment, wave64 and 64 workitems. Replay uses 124-byte packed and 196-byte external records.

## Runtime checks

The current guard requires full M/N tiles, K divisible by DepthU, and each batch’s A/B base and row stride aligned for the 16-byte load. The scratch runner counts executed 128-bit lane loads inside the uploaded A/B ranges, checks bounds and verifies output values, padding and argument-record guards independently.

| Input fixture | Wide A/B lane loads in either launch route |
| --- | --- |
| Aligned 16×16×32 | 64 / 64 |
| 16×16×64, two batches with 12 FP16 padding elements in B’s batch stride | 128 / 128, from the first batch |
| Odd A or B stride | 0 / 0 |
| A or B base shifted by one FP16 element | 0 / 0 |
| K=33 with aligned row strides | 0 / 0 |
| Independent M or N edge with aligned operands and strides | 0 / 0 |

For each route and device LTO build, both LLVM arms agree with the CPU GEMM oracle and retain the input-record guards. Shifted A and missing-bias fault injections fail the second record. The named API rejects other targets, 32×16, compact K1, alternate operand layout, FP16 C/D and DepthU64 for this experiment.

All 196 previously admitted grouped assembly comparisons and ten representative K0 comparisons stay byte-identical. The K0 checks include its existing `--lds-copy register128` flag. Native YAML and the named scalar request produce identical output. Three complete layers of the opt-in candidate repeat exactly, including assembly, relocatable object and HSACO. All four focused K1 CTests pass per LTO build.

## Static differences

| Device LTO | Profile | 128-bit global load sites | Scalar FP16 global load sites | `s_waitcnt` sites | Metadata VGPRs / SGPRs |
| --- | --- | ---: | ---: | ---: | --- |
| Off | Scalar | 0 | 49 | 21 | 112 / 76 |
| Off | Guarded wide | 6 | 49 | 34 | 108 / 82 |
| On | Scalar | 0 | 49 | 21 | 104 / 80 |
| On | Guarded wide | 6 | 49 | 34 | 100 / 82 |

The descriptor reports `.amdhsa_next_free_vgpr 129` and 6,528 LDS bytes in all four arms. All four metadata records report zero private bytes. Static counts include both branches in the candidate and cannot determine which arm is faster. The [evidence table](gfx942-k1-register128.tsv) includes exact artifact hashes.

## Reproduction

Use host Clang 20.1.2, ROCm 7.2.4 AMD LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, and build the standalone generator separately for each device LTO mode. Set `GENERATOR`, `LLVM_BIN`, `ROCJITSU_RUNNER` and `GFX942_PROFILE` to the respective binaries and simulator profile.

```sh
"$GENERATOR" --emit-config k1 --target gfx942 --output scalar.s
"$GENERATOR" --emit-config k1 --target gfx942 --output wide.s --lds-copy register128
for arm in scalar wide; do
  "$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$arm.s" -o "$arm.o"
  "$LLVM_BIN/ld.lld" -shared --no-undefined "$arm.o" -o "$arm.hsaco"
  symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' "$arm.s")
  TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" "$arm.hsaco" \
    "$symbol" --gfx942-k1-bundle-fixtures
done
ctest --test-dir "$BUILD_DIR" --output-on-failure -R '^llvm-k1-(gfx90a|gfx942)-(kernel|catalog)$'
```

The normal runner command covers the shared numerical and fault fixtures. The instrumented CPU replay used `--gfx942-k1-staging-probe` and the trace switch `TL_ROCJITSU_K1_WIDTH_TRACE=1`. Its K=33 input uses an aligned A stride of 40 FP16 elements. Its N-edge uses an aligned B stride of 16 FP16 elements.
