# gfx1250 ordinary M/N and M/K HSS row 0

The same scalar 256×128 DepthU64 generator now accepts two named M-contiguous layouts. Both use the existing ordinary traversal, operand loads, WMMA reduction and FP32 output. M/N reads consecutive A elements along M and B elements along N. M/K reads consecutive A elements along M and B elements along K. Hardware testing remains pending.

| Native catalog row 0 | Source UID | LLVM request |
|---|---|---|
| `gfx1250_Cijk_Ailk_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml` | `0uU7R8HqSvDx` | `k0-256x128-depth64-wmma32-mn` |
| `gfx1250_Cijk_Ailk_Bljk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml` | `0uU7R8ZM6Mb5` | `k0-256x128-depth64-wmma32-mk` |

The sources are under `gfx1250/GridBased` at commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Both use ordinary strided GSU1, FP16 A/B, FP32 C/D, host alpha with optional per-row scaling, 128 threads, PGR2 and an eight-by-four WMMA fragment grid per wave. The exact catalog selection is M128×N128×K128, batch 1, with all four pitches 128.

## What the checks prove

Each pinned writer image and each LLVM image passes the existing bounds-checked CPU replay on the same inputs.

| Fixture | FP32 D values | Untouched D slots |
|---|---:|---:|
| Exact catalog shape | 16,384 | 24 |
| Full 256×128 tile | 32,768 | 2,072 |
| Spatial edge, K129 and two batches | 66,306 | 3,918 |
| Zero alpha with null operands | 66,306 | 3,918 |
| Zero beta with null C | 66,306 | 3,918 |

Additional cases check vector alpha, FP32 and FP16 bias, ReLU and unsupported activation. The two operand layouts use the same CPU oracle and independently packed input buffers. Swapping either native reference fails its pinned artifact check. Replaying either generated kernel with the other layout’s B storage fails at the first FP32 D value in both LTO modes. The named configurations reject the opposite M-contiguous layout, K/K, FP16 C/D and prefetch 1. The DMA test selector accepts K/N only.

In both LTO builds, all 33 v3 argument fields match the relevant native image. The metadata preserves a 176-byte kernarg segment with eight-byte alignment, a 32-lane wave and a 128-thread workgroup. Generated assembly, relocatable objects and linked code objects reproduce byte for byte. Both scalar images use zero LDS, zero scratch and zero VGPR spills. The existing K/N scalar and Tensor DMA controls and all four grouped 256×128 HHS controls retain their exact assembly bytes. Eight focused CTests pass in each LTO mode.

## Reproduce

Configure once each with `TL_ENABLE_LLVM_LTO=OFF` and `ON` using the pinned LLVM 22 SDK. Set `TL_GFX1250_K0_MN_HSS_ROW0_NATIVE` and `TL_GFX1250_K0_MK_HSS_ROW0_NATIVE` to the exact writer images below. Set the established `TL_ROCJITSU_GFX1250_RUNNER` and `TL_ROCJITSU_GFX1250_CONFIG` for the numeric checks.

```bash
cmake --build "$build" --target generator-llvm-ordinary
ctest --test-dir "$build" -R '^llvm-k0-gfx1250-(mn|mk)-hss-row0(-rocjitsu)?$' --output-on-failure
"$build/generator-llvm-ordinary" --emit-config k0-256x128-depth64-wmma32-mn \
  --target gfx1250 --output ordinary-mn.s
"$build/generator-llvm-ordinary" --emit-config k0-256x128-depth64-wmma32-mk \
  --target gfx1250 --output ordinary-mk.s
```

| Layout | Pinned writer HSACO SHA-256 | LLVM LTO off HSACO SHA-256 | LLVM LTO on HSACO SHA-256 |
|---|---|---|---|
| M/N | `05626aaa72eb666bbd6b17a3a70b4cb56fc6fdc6f34eb82b830174a795d9034d` | `22ac64dab8a9e02b35f19b4c0fa20978c21b5ade851369f0bf9753c3db25fa22` | `765280d1a378596bc546a7682566e11cb14845e03400f73fceecad9d12cae54c` |
| M/K | `378290bb82b79996d718209a3f8c048091ecee40e230d18a41a579817d0dcb08` | `b3548d6a4639a2e43160815b781dafef8d151925dfbd7d7bc30f6b8fb0a5e6ad` | `27918924027aef9505ba2c94b4f6a807958b9ac9747c790757f7c08071bdbc9d` |
