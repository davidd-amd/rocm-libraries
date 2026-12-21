# gfx1250 ordinary M/N HSS row 0 with Tensor DMA

The named M/N profile matches the pinned writer in CPU replay with device LTO off and on. It uses the same paired Tensor DMA publisher as ordinary K/N. On an aligned full tile, the model issues 44–47% fewer wave instructions than scalar LLVM. The pinned writer issues about one fifth as many instructions as the DMA profile. Device correctness and timing are pending. [Model and image receipts](gfx1250-k0-mn-hss-row0-tensor-dma.tsv)

M-contiguous A changes the tensor view to 256×64 elements. The existing transposed LDS reader consumes that view. N-contiguous B retains its 128×64 view. Wave zero publishes B into the first 16 KiB and A into the next 32 KiB. The shared wait and barrier protect the two WMMA K32 steps per panel.

| Fixture | A+B DMA panel pairs | FP16 addresses checked for DMA | FP32 D values checked |
| --- | ---: | ---: | ---: |
| Pinned M128×N128×K128 | 0 | 0 | 16,384 |
| Full M256×N128×K128 | 2 | 49,152 | 32,768 |
| Multi-tile M512×N256×K384 | 24 | 589,824 | 131,072 |
| Full tile with odd A pitch 257 or shifted B | 0 | 0 | 32,768 each |
| Batched M257×N129×K129 | 0 | 0 | 66,306 |

Each DMA case checks the requested global addresses and every live LDS fragment. The scalar fallback covers partial K, spatial edges, misalignment and zero alpha. Separate fixtures check scale, both bias widths and ReLU. Invalid split and grouped launch packets leave D unchanged. The generated image retains all 33 v3 launch fields in the 176-byte segment and uses 48 KiB LDS, zero scratch and zero spills. Two emissions match exactly through assembly, relocatable and linked bytes. Five existing gfx1250 ordinary profiles and both 16×64 gfx942 DepthU64 profiles retain their exact assembly in both LTO modes.

| Arm | Model wave instructions, LTO off | LTO on |
| --- | ---: | ---: |
| Pinned writer | 11,006 | 11,006 |
| Scalar LLVM | 107,288 | 116,732 |
| Tensor DMA LLVM | 56,722 | 64,802 |

The aligned tile executes 512 WMMA instructions for every arm. Model instruction counts describe the simulated dispatch. GPU timing requires a device run.

## Reproduce

Use ROCm 7.2.4 LLVM SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The ordinary source is `gfx1250/GridBased/gfx1250_Cijk_Ailk_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml`, row 0, UID `0uU7R8HqSvDx`, at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original linked SHA-256 is `05626aaa72eb666bbd6b17a3a70b4cb56fc6fdc6f34eb82b830174a795d9034d`.

Configure with `TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA=ON` and supply the original with `TL_GFX1250_K0_MN_HSS_ROW0_NATIVE`. Set `TL_ROCJITSU_GFX1250_RUNNER` to the current fixture runner and `TL_ROCJITSU_GFX1250_CONFIG` to the gfx1250 functional configuration. Use one build per `TL_ENABLE_LLVM_LTO=OFF|ON`.

```bash
cmake --build "$build" --target generator-llvm-ordinary
ctest --test-dir "$build" -R '^llvm-k0-gfx1250-mn-hss-row0(-dma)?(-rocjitsu)?$' --output-on-failure
"$build/generator-llvm-ordinary" --emit-config k0-256x128-depth64-wmma32-mn-tensor-dma \
    --target gfx1250 --output ordinary-mn-dma.s
```
