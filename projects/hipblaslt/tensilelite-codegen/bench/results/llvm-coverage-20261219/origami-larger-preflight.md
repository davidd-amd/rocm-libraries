# gfx950 larger MFMA32 tiles

The shared LLVM generator produced 18 additional ordinary K0 macro tiles with the same launch ABI. Every tile passed five CPU numerical cases with device LTO enabled and disabled. The largest validated object used 55,552 bytes of LDS. All objects used zero scratch. These results establish functional coverage and provide resource figures for selecting physical GPU benchmarks.

## What the generator accepts

Use `generator-llvm-ordinary --emit-config k0-160x32-256-mfma32 --target gfx950 --output kernel.s --prefetch 2`. Each shape uses four wave64 waves, a 2×2 wave group, a 16×16×32 FP16 MFMA instruction, DepthU 32, FP32 C/D and ordinary scalar LDS staging. A wave can cover up to eight fragments along either axis and up to sixteen fragments across both axes. The app keeps its existing IDs 32–47 and assigns IDs 48–65 to the larger configurations.

The bound admits 18 larger shapes. The 64×256 and 256×64 shapes also passed with each of the three alternate A/B memory layouts. The named configuration route rejected 256×96, 288×32 and direct128 staging on 160×32. The test for catalog intake also rejects mismatched fragment geometry and StreamK 5.

## What was measured

| Check | Result |
| --- | --- |
| Code generation, assembly and linking | 48 code objects. Repeat runs matched assembly and relocatable ELF bytes within each LTO setting. |
| Launch ABI | All 48 reported the original K0 symbol, argument metadata, segment sizing, kernarg pointer, workgroup IDs and preload settings used by the original 256-thread profile. |
| CPU numerical comparison | 240 rocJitsu runs of the assembled gfx950 ISA. Each code object covered aligned inputs, shifted A with a long K remainder, shifted B with odd strides and two batches, pointer-array batches, and K=0. The replay also checked destination padding and unused buffers. |
| Earlier Origami profiles | All 16 default-layout shapes matched the parent generator's assembly byte for byte with device LTO enabled and disabled. |
| Existing kernels | Nine K0, K1 and 16×16 profile/target pairs matched the parent generator in both LTO builds. Existing 256×128 and 256×256 direct128 requests retained their explicit refusal in this scalar build. |
| LDS, VGPR, AGPR, SGPR and scratch | 29,568–55,552 B LDS, 192–466 reported VGPRs, 20–210 AGPRs, 74–106 SGPRs and 0 B scratch. The preflight verifies at most 512 reported VGPRs, 256 AGPRs, 56 KiB LDS and zero scratch for this cohort. These checks apply to the tested objects. |
| Ordinary YAML imports | `llvm-k0-yaml-prefetch` passed in both builds. Synthetic ordinary catalog rows for 96×128, 160×32 and 64×256 selected the same assembly as their named configs. |

The 12 pinned gfx950 HSS Origami catalogs contained 216 records with these geometries at `507324fffa5`. All record StreamK 5 and GSU 0. The catalog reader continued to reject all 216. The named configuration uses the shapes for ordinary GEMM. The StreamK work distribution and workspace contract require separate implementation and verification.

The build used Clang 20.1.2 with a GCC 14 sysroot and the ROCm 7.2.4 LLVM SDK and device assembler. The readout and CPU replay cover code generation and correctness. GPU timings and hardware occupancy remain unmeasured.
