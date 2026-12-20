# gfx1250 Tensor DMA with M-contiguous A and FP16 output

The existing one-bank A+B Tensor DMA loop and FP16 epilogue work together for two pinned grouped rows. `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA=ON` selects those rows as well as their existing FP32-output counterparts. The option defaults to off. Physical GPU timing remains pending.

## Pinned requests

These are GridBased row 1 in the gfx1250 catalogs from writer commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Both use 32×32 tiles, DepthU256, PGR2, 128 threads and one split. Their 144-byte standalone v3 packet has the same 29 fields as the original writer. It carries FP32 host alpha at byte 64 and FP32 beta at byte 68. FP16 D and C pointers occupy bytes 72 and 80. The optional FP32 alpha-scale vector points from byte 104, and the bias pointer at byte 112 uses the existing bias-type field.

| Layout | Named request | Catalog basename | UID |
| --- | --- | --- | --- |
| A contiguous in M, B contiguous in K | `k1-gfx1250-gridbased-mk-hhs` | `gfx1250_Cijk_Ailk_Bljk_HHS_BH_Bias_GG_HA_S_SAV_UserArgs.yaml` | `0uU7R8YCvQG3` |
| A contiguous in M, B contiguous in N | `k1-gfx1250-gridbased-mn-hhs` | `gfx1250_Cijk_Ailk_Bjlk_HHS_BH_Bias_GG_HA_S_SAV_UserArgs.yaml` | `0uU7R8GcewIA` |

| Layout | Catalog SHA-256 | Native linked HSACO SHA-256 |
| --- | --- | --- |
| M/K | `8fba42b755e6ca3fc2c26fe23cbf85b6b911ac6af19656c9583ee1267415a00c` | `888493566454f19831bf79a8220ecec0d7fb46e744eb840f03af4b474f9c6343` |
| M/N | `0b724eb30774d6eb14f629bff1f30e9aee17c5ff84745e15c6fb786523955fe0` | `d2c41242f6ab5b7cfd08c529bcb879d6c4fe9314254b5c57fe9e5e8caab50aa3` |

M/K uses a transposing LDS read for A and a direct read for B. M/N uses the transposing LDS reader for each operand. Both use the existing scalar fallback for partial tiles, K tails, odd strides or shifted pointers. The output stage applies host alpha, beta, optional scale, bias and activation, and rounds the result to FP16 D.

## CPU verification

The pinned original and LLVM images were replayed for packed and external records. The CPU oracle checks exact FP16 D bytes, padding, record workspace and allocation guards. Fixtures exercise active scale, FP32 and FP16 bias, activation, nonzero beta and a zero-alpha/zero-beta record with null A/B/C. The LLVM checks also verify each published A/B panel's footprint at nonzero M/N/K and batch origins, above 4 GiB, and confirm rejection of an unsupported split. Removing the tensor wait or publication barrier produces an LDS race. Shifting the A LDS read fails the output check.

The named and exact catalog routes emit the same assembly. Both device LTO modes reproduce that assembly and its linked HSACO, match all native argument fields and reject the alternate catalog row. The existing 256×128 row-0 DMA image, M/K and M/N HSS images, and K/N and K/K HHS images match their published linked hashes in both LTO modes. Ten other whole-assembly comparisons pass.

| Layout | LTO | LLVM linked HSACO SHA-256 |
| --- | --- | --- |
| M/K | Off | `22277283008e39309fdddeeb6d3434ce2c311c0243440c7ba10a4dcb30087d01` |
| M/K | On | `fa4a888f4339f1ca5259bf2ab6ccffc2f2f0a64ede6c575f0b2a139aba06a989` |
| M/N | Off | `c010a9fa99e495eb5dd2c08a54a33680bc2790057a39776a356551f957bf9744` |
| M/N | On | `15ba3038c75080fb2984bbf28f1d86368cca4f96d57596adf7b4ff4e0d55f45c` |

The 192-workgroup, K1024 CPU fixture checks 196,608 FP16 D cells and 768 publications per operand. LLVM uses 32 KiB LDS and zero private bytes per workitem in both modes. The native images use 64 KiB LDS.

| Layout | Pinned writer | LLVM scalar, LTO off / on | LLVM Tensor DMA, LTO off / on | Tensor DMA VGPRs, off / on |
| --- | ---: | ---: | ---: | ---: |
| M/K | 948,096 | 10,285,440 / 10,249,728 | 1,051,776 / 1,052,928 | 92 / 91 |
| M/N | 908,544 | 11,441,280 / 11,406,336 | 1,040,256 / 1,049,856 | 111 / 110 |

The instruction counts are executed wave instructions for the packed CPU fixture.

With the option enabled and `TL_ROCJITSU_GFX1250_RUNNER` and `TL_ROCJITSU_GFX1250_CONFIG` configured, run the existing assembly and CPU integration tests.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx1250-gridbased(-rocjitsu)?$'
```
