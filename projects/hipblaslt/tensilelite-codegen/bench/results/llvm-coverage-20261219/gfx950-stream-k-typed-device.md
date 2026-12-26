# Verify typed Stream-K catalog kernels on gfx950

The HIP runner has correctness fixtures for HHS rows 161 and 174 and BSS
row 162. It checks the original linked kernel and LLVM with the same
input matrices, launch packet, FP32 workspace oracle, and guarded output
allocations. HHS uses FP16 C and D, with FP32 bias in the aligned case and
FP16 bias in the batched edge case. BSS uses BF16 A and B with FP32 C and D
and FP32 bias. All cases use active beta, a scale vector, and ReLU.

The host runner builds with Clang 20 and ROCm 7.2.4. Bounds-checked CPU
replay passed both fixtures per row on the pinned writer and both LLVM
device-LTO images. The same images passed the MI350X device checks below.
Swapping the HHS and BSS images failed both CPU negative controls. The six existing HSS catalog
fixtures retained identical packet, operand and reference bytes.

| Runner row | Real source | Matched D elements per image | Matched FP32 partials per image |
| --- | --- | ---: | ---: |
| `161` | [HHS row 161](gfx950-stream-k-hhs-row161.md) | 32,710 | 130,840 |
| `174` | [HHS row 174](gfx950-stream-k-hhs-row174.md) | 13,126 | 52,504 |
| `162-bss` | [BSS row 162](gfx950-stream-k-bss-row162.md) | 32,710 | 130,840 |

Build the [HIP runner and both generator configurations](gfx950-stream-k-device.md)
with the pinned toolchain. Use the original HSACO hashes in the linked
row receipts before dispatch. For example, with `catalog` and `original`
set to the pinned HHS YAML and the original row 174 HSACO:

```bash
row=174
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
original_symbol=$("$llvm/llvm-readobj" --notes "$original" |
  awk '/^    \.name:/ && !n++ {print $2}')
for lto in OFF ON; do
  build="$out/build-$lto"
  mkdir -p "$out/$lto"
  base="$out/$lto/hhs-174"
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$base.s" --solution-index "$row" --stream-k-parts 4
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 \
    -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  "$out/k0-bench" --stream-k-catalog verify "$row" \
    "$original" "$original_symbol" "$base.hsaco" \
    tensilelite_stream_k5_split4_depth128_64x32_hhs
done
```

| Pinned source row | HIP runner row | LLVM ELF symbol |
| --- | --- | --- |
| HHS 161 | `161` | `tensilelite_stream_k5_split4_depth128_hhs` |
| HHS 174 | `174` | `tensilelite_stream_k5_split4_depth128_64x32_hhs` |
| BSS 162 | `162-bss` | `tensilelite_stream_k5_split4_depth128_bf16` |

For BSS, use solution index 162 for generation and `162-bss` for the HIP
runner. For every row and LTO mode, expect two `stream_k_catalog_verified`
records from the original and two from LLVM. Each requires matching D
bits, FP32 partials, queue flags, and allocation guards.

## MI350X device results

Alola job `67126687` passed all 24 verification checks from source
`dbcf70abd4e`. On each row and LTO setting, both the pinned writer and
LLVM passed the aligned and batched edge fixtures. Checks covered exact
D, valid FP32 workspace partials, queue flags and allocation guards.
The HIP driver and runtime version were both `71460850`.

The three writer images and six LLVM images matched their published CPU
replay hashes. Clang 20.1.2 and AMD LLVM 22 `f58b06dce` built the LLVM
images in the local ROCm container. Alola built the HIP runner with GCC
13.3.1. An initial Alola generator build stopped at a GCC
`-Wmaybe-uninitialized` diagnostic. The successful run used prebuilt
images and kept the runner's checks enabled.

These rows are supported by `--stream-k-catalog verify`. A device timing
comparison needs a qualified timing profile for the chosen typed row.
