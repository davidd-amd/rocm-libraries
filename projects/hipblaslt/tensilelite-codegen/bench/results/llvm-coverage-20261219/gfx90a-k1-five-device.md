# MI210 grouped K1 staging comparison

The five-arm runner is ready for MI210. One pinned TensileLite writer image and four LLVM choices passed CPU replay for both launch routes. The same recipe generates both LLVM LTO builds, checks their bytes, verifies on the device and then measures. GPU timings are pending.

## Run on MI210

From the ROCm libraries checkout, use the ROCm 7.2.4 developer SDK pinned to AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e` and host Clang 20.1.2. Point `GFX90A_ROW2_ORIGINAL` to the pinned writer image, or set `WRITER_TENSILELITE` and `WRITER_PYTHON` so the script can rebuild it. The writer helper was verified with Python 3.12 and `rocisa` source from `507324fffa540b53e9e2d4da45ddce57742c5417`.

```sh
export ROCM_PATH=/opt/rocm
export CXX=/usr/bin/clang++-20
export GFX90A_ROW2_ORIGINAL=/absolute/path/to/original.hsaco
recipe=projects/hipblaslt/tensilelite-codegen/bench/results/llvm-coverage-20261219

COMPARE_B_STAGING=1 PREFETCH_GLOBAL_READ=2 HIP_DEVICE=0 bash "$recipe/gfx90a-k1-register128-mi210.sh"
COMPARE_B_STAGING=1 PREFETCH_GLOBAL_READ=1 HIP_DEVICE=0 bash "$recipe/gfx90a-k1-register128-mi210.sh"
COMPARE_B_STAGING=1 PREFETCH_GLOBAL_READ=0 HIP_DEVICE=0 bash "$recipe/gfx90a-k1-register128-mi210.sh"
```

Prefetch depth 2 is the default. Each command uses its selected prefetch depth for all four LLVM arms and the same pinned TensileLite writer image for catalog row 2. Each command builds both LTO modes and checks all 24 assembly, object and code-object hashes against its manifest. Both LTO builds must pass device correctness before timing. `VERIFY_ONLY=1` ends after that check. `PREPARE_ONLY=1` builds and validates the artifacts on the host. The existing native/scalar/A-only comparison runs with `COMPARE_B_STAGING=0` at the default prefetch depth.

The recipe writes a separate directory and `cohort.tsv` for each invocation. Each five-arm verification and timing file also records its prefetch depth and LTO mode. Report prefetch 0, 1 and 2 latencies as separate cohorts. The common native image gives each cohort a reference. A direct prefetch-depth comparison needs a single device run that interleaves both depths on the same uploaded buffers and inputs.

## What is measured

The five arms share the same loaded inputs and launch records. Each runs all eleven single-workload checks and all four 80-record groups on the packed and external routes before and after timing. K224 drives seven full blocks. K225 drives the same blocks plus a one-element drain with 16-byte A and B strides. Both are correctness checks. Each D value, padding slot and guard is checked against the CPU fixture. The runner verifies that the kernel leaves the argument records intact.

| Timed cohort | A-only uses wide loads | B-only uses wide loads | A+B uses wide loads |
| --- | --- | --- | --- |
| Aligned 64×64×64 | A | B | A and B |
| Odd stride or shifted A | — | B | — |
| Odd stride or shifted B | A | — | — |
| K65 with aligned A/B strides | — | — | — |

Each 20-round cycle puts every image in each of five positions four times. Every distinct ordered pair of adjacent image samples occurs five times per cyclic sequence, including round boundaries. Defaults are six warmup rounds and twenty launches per sample. The script publishes `off-time.tsv` and `on-time.tsv` only after the respective post-timing correctness check completes. `ROUNDS` must be a positive multiple of twenty in the five-arm mode.

## Verified locally

The HIP runner built with the real ROCm headers and libraries. The C++ fixture test checks the complete order cycle at compile time and checks the packed strides for all 320 timed records and both long correctness cases. Each preparation command checks 24 artifact hashes with the same pinned original. The pinned original and all twenty-four LLVM images passed the same 30 shared rocJitsu case and route combinations, including 2,645,888 D values and 308,018 untouched padding slots per image. The device correctness and timing checks still need MI210.
