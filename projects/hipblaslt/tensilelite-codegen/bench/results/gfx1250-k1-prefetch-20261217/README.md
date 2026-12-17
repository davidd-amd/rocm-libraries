# gfx1250 grouped K1 prefetch

**K1 reuses K0's Wave32 prefetch loop for both grouped launch routes.** With
aligned A+B staging, prefetch 1 allows four younger load instructions to remain
pending during WMMA. Prefetch 2 allows eight during the first WMMA and four
during the second. Default K1 assembly is byte-identical to the previous branch.

## What K1 reuses

The packed or external decoder selects a record and supplies its dimensions,
matrix addresses and strides to the same reduction builder used by K0. The
builder derives each lane's B slice from the tile width and workgroup size.

| Kernel | Output tile | Work-items | B slice per lane | LDS tile |
| --- | --- | ---: | ---: | ---: |
| K0 | 32 × 32 | 128 | 16 bytes | 2 KiB |
| K1 | 16 × 16 | 32 | 32 bytes | 1 KiB |

Each K1 block issues two 16-byte A loads and two 16-byte B loads per lane.
LLVM schedules the local-memory waits and removes the workgroup barriers because
K1 has one wave. The oldest B slice is published to LDS before its WMMA.
LDS waits protect publication and reuse. Full aligned output tiles use this
pipeline through the last full K group. Short tails use bounds-checked loads.
Unaligned operands and edge tiles use the guarded queue. The wait count is
the maximum number of global load instructions that may remain pending in
the wave.

```mermaid
flowchart LR
    routes["Packed or external record"] --> inputs["Matrix addresses, dimensions and strides"]
    inputs --> loads["Issue A and B for three K blocks"]
    loads --> w0["Wait to 8 pending loads and compute block 0"]
    w0 --> w1["Wait to 4 and compute block 1"]
    w1 --> w2["Wait to 0 and compute block 2"]
```

| Backend O2 | Global waits per full aligned group | LDS | VGPRs LTO off / on | SGPRs LTO off / on |
| --- | --- | ---: | ---: | ---: |
| Prefetch 0 | Scalar staging | 0 B | 68 / 68 | 72 / 66 |
| Prefetch 1, wide | 4 → 0 | 1,024 B | 84 / 69 | 76 / 74 |
| Prefetch 2, wide | 8 → 4 → 0 | 1,024 B | 83 / 83 | 76 / 74 |

All six linked images above report zero scratch. Physical GPU timings are
needed to decide which schedule to use.

## What the checks prove

Both grouped routes passed **232,512 rocJitsu launches** across the grids below.

| rocJitsu check across both routes | Profiles | Launches passed | What it checks |
| --- | ---: | ---: | --- |
| High-address GEMM | 36 | 77,760 | CPU GEMM and D padding across record order, alignment, beta and per-record epilogues above 4 GiB. |
| Record boundaries | 36 | 1,296 | Both decoders handle up to 129 records, with empty records mixed in. |
| Partial workgroup grids | 36 | 39,600 | Positive and negative block mapping and XCC stripes write exactly the expected tiles. |
| Late record prefixes | 36 | 6,336 | Prefixes around duplicate and late record offsets stay within the expected record and tile ranges. |
| Exhaustive K tails | 20 | 107,520 | Every K from 0 through 223 matches CPU GEMM and D padding with aligned and odd operand strides. |

The 36 replay profiles cover all 32 prefetch combinations and four
prefetch-0 controls. Prefetch 0 produces the same bytes for all four staging
builds at a given optimization and LTO setting. The exhaustive tail grid
covers both prefetch levels in combined staging and all three levels in
scalar staging, each with both backend optimization and LTO settings.

- Both routes use the same 144-byte launch ABI. Packed records use a separate
  table of 4-byte workgroup offsets and 124-byte payloads. External records
  retain their 196-byte stride.
- The assembly check pairs both halves of each loaded B slice with its LDS
  stores, then checks that LLVM leaves younger loads pending across WMMA.
  Relaxing the first prefetch-2 wait from 8 to 9 makes the wait checker flag
  an unfinished load before an LDS store. Swapping the first B slice for
  the second makes rocJitsu disagree with CPU GEMM on the first output.
- The wait checker scanned all 32 prefetch images. Its 48 relative-read
  reports named registers outside the eight-register accumulator range.
- The high-address grid exercises K block counts around both queue sizes,
  record order, multiple batches, misaligned operands and per-record bias,
  activation and beta. The same seeded inputs run through each route.
- The functional simulator comes from rocJitsu
  `e87e18890e8f55caf444e6d7051c2a9e33c67b49`. The builds use host Clang 20.1.2
  and the ROCm 7.2.4 AMD LLVM 22.0.0git SDK.

## Repeatability and regressions

- Seven generation rounds per profile matched all 48 K1 assemblies,
  objects and linked images. A clean archive of `42613040971` reproduced
  them byte for byte. Explicit prefetch 0 matched the default K1 images
  from the previous branch across all four compiler builds.
- All 48 gfx1250 K0 profiles matched their previous bytes and passed
  rocJitsu smoke and the original split-K converter. The older gfx90a and
  gfx1100 K0 profiles matched their previous bytes and passed rocJitsu
  against CPU GEMM. gfx90a K1 matched its previous bytes and passed both
  grouped routes with three and nine records through the HIP runtime in
  rocJitsu, with LTO on and off.
- All 97 CTests passed with LTO on and all 97 passed with it off. The
  LLVM 20 compatibility build passed all 93 tests.

[Build the candidate and replay both routes](../../README.md#try-gfx1250-k1-prefetch)
