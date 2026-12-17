# gfx1250 K0 LLVM prefetch

**LLVM now allows younger global reads to remain pending across WMMA for
aligned A+B staging.** Prefetch 1 issues two K blocks together and prefetch 2
issues three. The default K0 request selects prefetch 0. Hardware timing is
needed to choose a schedule.

## What changes in the kernel

Each K block starts with two 16-byte A reads and one 16-byte B read per lane. The
oldest B slice is written to the same 2 KiB LDS tile used by prefetch 0. LLVM
gets scheduling boundaries and the `amdgpu-synchronize-as:local` annotation
on the fences. It chooses the wait counts and allocates the registers.

```mermaid
flowchart LR
    l["Issue A and B for K blocks 0, 1, 2"] --> p0["6 loads may remain pending. Publish B0 and compute WMMA 0."]
    p0 --> p1["3 loads may remain pending. Publish B1 and compute WMMA 1."]
    p1 --> p2["Finish all loads. Publish B2 and compute WMMA 2."]
```

The figure shows one complete prefetch-2 group. The wait count is the maximum
number of global load instructions that may still be pending in the wave.
The aligned loop repeats this sequence for the next three K blocks. B
publication and release each wait for LDS and synchronize the workgroup. A
short final group consumes its remaining full blocks individually. A final
partial K block uses bounds-checked scalar loads. Tiles with incomplete M or N, unaligned operands,
and other staging choices use the guarded register queue. LLVM can emit a
full wait before WMMA on that path.

| Combined A+B staging at backend O2 | Global-load waits within a complete group | VGPRs LTO off / on | SGPRs LTO off / on |
| --- | --- | ---: | ---: |
| Prefetch 0 | No cross-block lookahead | 58 / 58 | 70 / 71 |
| Prefetch 1 | 3 → 0 | 88 / 73 | 76 / 76 |
| Prefetch 2 | 6 → 3 → 0 | 88 / 88 | 76 / 76 |

All three use 2 KiB of LDS and zero scratch on these builds. At O2 with LTO
off, moving the masked K tail after the full-block drain reduced the candidate's
register count from 108 to 88 VGPRs for both prefetch modes. These counts come
from the linked code objects.

## Verification

All eight combined A+B prefetch profiles passed **230,624 extended rocJitsu
checks**, in addition to the focused queue and smoke checks.

| Extended check | Dispatches | What it proves |
| --- | ---: | --- |
| Operand grid | 131,072 | Aligned and unaligned A and B, odd strides, edge tiles and short K tails match CPU GEMM. |
| Fractional grid above 4 GiB | 93,312 | Fractional inputs, longer reductions, multiple batches and beta-aware output match CPU GEMM at high addresses. |
| Partial grid mapping | 6,240 | Launch prefixes write only their assigned tiles, including signed block order and incomplete stripes. |

- A clean package from `f2f8ef203e0` built 48 profiles across four staging
  modes, three prefetch levels, two backend optimization levels and two LTO
  settings. Seven generation rounds per profile yielded the same assembly,
  object and linked code bytes. All 16 prefetch-0 images also matched the
  previous revision byte for byte.
- The assembly check identifies each B load group and verifies that its own
  slice reaches LDS before the matching WMMA. It also detects a full global
  wait inserted before the first WMMA.
- Changing the first prefetch-2 wait from 6 to 7 made the wait checker flag
  an unfinished global read at the first LDS store. Changing that store to
  publish the next B slice caused a CPU GEMM mismatch on the first output.
- The rocJitsu wait checker scanned all 32 prefetch images. Its 48 reports
  came from relative-register reads. Each flagged register is outside the
  eight-register accumulator range used by the instruction.
- The host keeps the original 176-byte K0 argument layout. The replay exercises
  staggered order, odd strides, edge and tail loads, pointer-array batches,
  split-K workspace, the original conversion kernel and optional output work.
  All 48 profiles passed the replay with aligned and unaligned pointer-array
  batches in the same launch. The 32 prefetch profiles also passed 660 cases
  each around empty reductions, group boundaries, alignment and high
  addresses. Every case checked the output and its padding against CPU GEMM.
- All four gfx1250 K1 builds matched their previous bytes and passed both
  grouped launch routes. gfx90a and gfx1100 K0 matched their previous bytes
  and passed one-tile and multiple-tile rocJitsu comparisons. Twelve more
  gfx90a K0 prefetch, staging and LTO combinations matched their previous
  assembly byte for byte.
- All 97 CTests passed with device LTO on and all 97 passed with it off. The
  LLVM 20 compatibility build passed 93 tests. gfx1250 requires LLVM 22.
- The tests use the rocJitsu functional model at source revision
  `e87e18890e8f55caf444e6d7051c2a9e33c67b49`, host Clang 20.1.2 and the
  ROCm 7.2.4 AMD LLVM 22.0.0git SDK.

## Repeat the combined-staging grids

Build the K0 package with `--matrix --staging wide --backend-opt 1 --backend-opt 2`.
`profile_dir` is the package directory. `replay` is the built
`gfx1250_gemm_replay` executable and `sim_config` is the functional
`gfx1250_mi455x.json` profile.

```bash
set -euo pipefail
shopt -s nullglob
images=("$profile_dir"/wide-p[12]-lto-*-backend-o[12].hsaco)
test "${#images[@]}" -eq 8
for image in "${images[@]}"; do
    symbol=$(awk '$1 == ".amdhsa_kernel" { print $2; exit }' "${image%.hsaco}.s")
    test -n "$symbol"
    for grid in prefetch operand fractional mapping; do
        "$replay" "$sim_config" "$image" "$symbol" "--$grid-grid"
    done
done
```

[Build and replay instructions](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu) ·
[Prepare the hardware matrix](../../README.md#prepare-gfx1250-images-for-a-hardware-comparison)
