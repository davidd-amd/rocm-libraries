# Compare four gfx942 grouped K1 kernels on hardware

The optional run compares the pinned writer, LLVM scalar, LLVM B-only and LLVM A+B on the same gfx942 grouped inputs. The existing three-arm command remains available. CPU replay and artifact checks prepare both LTO builds. GPU correctness and timing still need the device.

## Build and run

Use the ROCm libraries checkout with the B-only generator and four-arm runner. Use host Clang 20.1.2 and the ROCm 7.2.4 SDK pinned to AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. `GFX942_ROW0_ORIGINAL` points to the pinned native code object. The earlier three-arm runbook shows how to rebuild the native artifact from the writer sources. [Pinned writer steps](gfx942-k1-register128-device.md#recreate-the-pinned-writer-image)

```sh
export ROCM_PATH=/opt/rocm
export CXX=/usr/bin/clang++-20
export GFX942_ROW0_ORIGINAL=/absolute/path/to/original.hsaco
recipe=projects/hipblaslt/tensilelite-codegen/bench/results/llvm-coverage-20261219
HIP_DEVICE=0 bash "$recipe/gfx942-k1-four-device.sh"
PREFETCH_GLOBAL_READ=1 HIP_DEVICE=0 bash "$recipe/gfx942-k1-four-device.sh"
PREFETCH_GLOBAL_READ=0 HIP_DEVICE=0 bash "$recipe/gfx942-k1-four-device.sh"
COMPARE_A_STAGING=1 PREFETCH_GLOBAL_READ=0 HIP_DEVICE=0 bash "$recipe/gfx942-k1-four-device.sh"
```

The first command uses prefetch 2, the default. Add `COMPARE_A_STAGING=1` to any command to include the LLVM A-only image. The optional run uses the same fixtures, native image, and both LTO modes. It checks 24 pinned artifacts for the selected depth and uses a 20-round cycle with each arm in every position four times and each distinct ordered predecessor pair five times. `ROUNDS` must be a positive multiple of twenty in this mode. Each command builds both LTO modes, checks the same original writer and catalog, and verifies the pinned assembly, object and image hashes for its selected depth. The four-arm default checks 18 artifact hashes. `PREPARE_ONLY=1` builds and checks the artifacts on the CPU host. `VERIFY_ONLY=1` runs GPU correctness for both LTO modes. A full run verifies both modes before measuring either mode.

## What runs on the device

Every image runs both the packed and external v3 routes on the same uploaded buffers and records. The runner checks nine directed fixtures and four 80-record cohorts against the CPU output, padding and argument-record checks. Each timed record is 32×32 with K64 or K65. The source is the pinned gfx942 row 0 16×16 DepthU32 kernel. The native image and all correctness inputs stay the same across the three prefetch depths of the LLVM kernels.

| 80-record cohort | B-only uses wide loads | A+B uses wide loads |
| --- | --- | --- |
| Aligned K64 | B | A and B |
| Odd A stride or shifted A base | B | — |
| Odd B stride or shifted B base | — | — |
| K65 with both row strides aligned | — | — |

Each 12-round cycle places every image in every position three times and uses each distinct ordered predecessor pair four times across the cyclic sequence. The default is six warmup rounds, twelve measured rounds and twenty launches per sample. `ROUNDS` must be a positive multiple of twelve. All cases are checked again after timing. Each invocation writes a separate receipt directory with `cohort.tsv`. Every verification and timing file identifies prefetch depth and device LTO mode. Optional five-arm results also carry their staging comparison flag.

## Local evidence

All three `PREPARE_ONLY=1` runs built the real HIP runner and both LTO generators and verified all 54 artifact hashes. The three runs used byte-identical native and HIP runner binaries. The C++ fixture test checks the 12-round schedule at compile time and both operand strides for each timed record. The pinned native and all eighteen LLVM images passed the same 26 case and route checks in CPU replay. Each image matched 660,416 D values and preserved 161,426 padding slots. Report latency separately for each prefetch depth and staging comparison. A direct depth comparison needs a single device run that interleaves both depths on the same uploaded buffers and inputs. [Prefetch 0 and 1 hashes](gfx942-k1-prefetch.tsv) · [Default prefetch 2 hashes](gfx942-k1-b-only.tsv)

The A-only images use wide A loads on aligned records and records with an odd B stride or a shifted B base. They use scalar loads when A is unaligned or the tile has a K tail. [A-only artifact hashes](gfx942-k1-a-only.tsv)
