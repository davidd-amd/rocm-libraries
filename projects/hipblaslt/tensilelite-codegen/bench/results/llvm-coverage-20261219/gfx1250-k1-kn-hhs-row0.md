# gfx1250 K/N HHS 256×128 named LLVM request

The named request composes the existing 8×4 row-0 configuration, paired 96 KiB Tensor DMA loop and HHS FP16 C/D epilogue. Both LTO modes pass packed and external CPU verification against pinned original row 0, UID `0uU7R8qF2vcH`. The other three HHS layouts remain separate candidates.

## Proof

| Fixture | Exact FP16 D values | D padding slots | LLVM staging |
| --- | ---: | ---: | --- |
| ExactLogic M256×N256×K128 | 65,536 | 4,120 | Four transfers, 98,304 in-range FP16 requests |
| Aligned M256×N129×K129 | 33,024 | 2,088 | Eight transfers, 82,689 in-range FP16 requests and 113,919 LDS zero slots |
| Full output, A pitch 129 | 65,536 | 4,120 | Scalar operand staging, zero DMA |
| Three grouped epilogues | 3,846 | 950 | Shared scale, FP16/FP32 bias, activation and null-inline-operand paths |

The original and each LLVM image passed all four cases with packed and external records. Checks included exact FP16 results, record guards, allocation bounds, race checking and both A/B LDS fragment addresses in the LLVM DMA arms. The 29 fields, v3 launch ABI, 144-byte size, alignment and workgroup constraint match the pinned original. Both LTO builds repeat assembly, object and HSACO exactly and reject PGR1. The existing 32×32 K/N HHS and all four 256×128 HSS outputs match their held assembly byte-for-byte.

| Image | SHA-256 | LDS | VGPRs | Private bytes |
| --- | --- | ---: | ---: | ---: |
| Pinned native | `6b5c43eefc7ec2c099302c29fe178ab0c94eedf66f314a3a5a9d744554d68f5e` | 224 KiB | 898 | 0 |
| LLVM LTO off | `b69dc9bbc727bc0874fe61c95ec67507f0452aaa7859e91375089ae333d36262` | 96 KiB | 712 | 0 |
| LLVM LTO on | `8881283bc98c2c6260314be34154137920f4881448b0ef5c6e2acf05d4e6e0fc` | 96 KiB | 711 | 0 |

The generated images report 20 and 32 scalar spills. Hardware behavior and timing are pending.

## Select the exact request

Use `--emit-config k1-gfx1250-gridbased-kn-256x128-hhs --target gfx1250 --output OUTPUT.s`. Configure the existing `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA`, `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA` and `TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL` options. The request uses the existing FP16 scalar output path and does not require the FP32 vector-output option. Existing CMake defaults remain intact. The named request retains the exact K/N operand layout and uses host alpha, independent of the K/K HSS device-alpha mode.

## Focused CTests

When the DMA and clipping options are enabled, run the two tests below.
The assembly check verifies repeated output and all 29 launch fields.
The rocJitsu check runs the same four fixtures on both grouped routes.
Set `TL_GFX1250_K1_KN_HHS_ROW0_NATIVE` to the exact pinned image at
configure time to compare and replay the original. Its SHA is checked
before generation. [CPU receipts](gfx1250-k1-kn-hhs-row0-cpu.tsv)

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx1250-kn-hhs-row0(-rocjitsu)?$'
```

## Reproduce the comparison

Build the standalone generator and shared rocJitsu runner with the above
options. Use the pinned ROCm 7.2.4 AMD LLVM revision
`f58b06dce1f9c15707c5f808fd002e18c2accf7e` for both device LTO builds.
Set `NATIVE` and `NATIVE_SYMBOL` to the exact row 0 image and exported
symbol. Pin the original image SHA-256 to the value in the table.

```bash
"$GENERATOR" --emit-config k1-gfx1250-gridbased-kn-256x128-hhs --target gfx1250 --output row0-hhs.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row0-hhs.s -o row0-hhs.o
"$LLVM_BIN/ld.lld" -shared --no-undefined row0-hhs.o -o row0-hhs.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' row0-hhs.s)
for route in packed external; do
    for fixture in full edge odd-a mixed; do
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX1250_PROFILE" "$NATIVE" "$NATIVE_SYMBOL" \
            --gfx1250-gridbased-kn-hhs-row0 "$route" native "$fixture"
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX1250_PROFILE" row0-hhs.hsaco "$symbol" \
            --gfx1250-gridbased-kn-hhs-row0 "$route" llvm "$fixture"
    done
done
```
