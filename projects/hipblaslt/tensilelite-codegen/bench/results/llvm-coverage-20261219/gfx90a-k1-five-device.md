# MI210 grouped K1 staging comparison

The five-arm runner is ready for MI210. One pinned TensileLite writer image and four LLVM choices passed CPU replay for both launch routes. The same recipe generates both LLVM LTO builds, checks their bytes, verifies on the device and then measures. GPU timings are pending.

## Run on MI210

From the ROCm Libraries checkout, use the ROCm 7.2.4 developer SDK pinned to AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e` and host Clang 20.1.2. Keep the script, writer helper and two reference TSVs together. Point `GFX90A_ROW2_ORIGINAL` to the pinned writer image, or set `WRITER_TENSILELITE` and `WRITER_PYTHON` for the helper to generate it. The helper was verified with Python 3.12 and `rocisa` source from `507324fffa540b53e9e2d4da45ddce57742c5417`.

```sh
export ROCM_PATH=/opt/rocm
export CXX=/usr/bin/clang++-20
export GFX90A_ROW2_ORIGINAL=/absolute/path/to/original.hsaco
repo=$(git rev-parse --show-toplevel)
recipe="$repo/projects/hipblaslt/tensilelite-codegen/bench/results/llvm-coverage-20261219"
COMPARE_B_STAGING=1 HIP_DEVICE=0 bash "$recipe/gfx90a-k1-register128-mi210.sh"
```

The script checks catalog row 2 and the original image by SHA-256, builds both LTO modes with the same input and backend settings, and checks expected assembly, object and image hashes for all eight LLVM artifacts. Both builds must pass all device verification cases before the first timing command. `VERIFY_ONLY=1` ends after device verification. `PREPARE_ONLY=1` builds and checks artifacts for a host without a GPU. Omit `COMPARE_B_STAGING=1` to run the existing native/scalar/A-only comparison.

## What is measured

The five arms share the same loaded inputs and launch records. Each runs all nine single-workload checks and all four 80-record groups on the packed and external routes before and after timing. Each D value, padding slot and guard is checked against the CPU fixture. The runner verifies that the kernel leaves the argument records intact.

| Timed cohort | A-only uses wide loads | B-only uses wide loads | A+B uses wide loads |
| --- | --- | --- | --- |
| Aligned 64×64×64 | A | B | A and B |
| Odd stride or shifted A | — | B | — |
| Odd stride or shifted B | A | — | — |
| K65 with aligned A/B strides | — | — | — |

Each 20-round cycle puts every image in each of five positions four times. Every distinct ordered pair of adjacent image samples occurs five times per cyclic sequence, including round boundaries. Defaults are six warmup rounds and twenty launches per sample. The script publishes `off-time.tsv` and `on-time.tsv` only after the respective post-timing correctness check completes. `ROUNDS` must be a positive multiple of twenty in the five-arm mode.

## Verified locally

The HIP runner built with the real ROCm headers and libraries. The C++ fixture test checks the complete order cycle at compile time and the packed alignment of all 320 timed records at runtime. The preparation command built both LLVM modes and checked all 24 assembly, object and code-object hashes. The shared rocJitsu cases matched all 26 case/route combinations for each of the nine linked images, including 2,641,792 D values and 307,026 untouched padding slots per image. The MI210 launches and timing require the physical device.
