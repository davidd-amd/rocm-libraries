# Rebuilding LLVM ValueTracking on gfx90a

With BOLT and device LTO enabled, K0 prefetch 0 and K1 both saved CPU
time in both 64-round BOLT comparisons. The repeats without BOLT
showed slowdowns. The stacked rebuild remains opt-in.

## What changed

The benchmark variant adds a Clang-built `ValueTracking.cpp` to the
existing rebuild of `LiveInterval.cpp`. Both comparison executables use
the same native wait adapter and register overlays. The candidate links
one more object ahead of the LLVM SDK archives.

The source matches ROCm LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.
Both builds use the established overlay flags with host Clang 20.1.2,
the ROCm 7.2.4 LLVM SDK, and BOLT 19.1.1 on a Ryzen AI 7 PRO 350.

## How it was measured

Each comparison used 64 interleaved pairs on a pinned CPU per request.
The four requests were gfx90a K0 prefetch 0, 1, and 2 and K1. Both device
LTO settings ran with and without host BOLT. The BOLT repeat trained a
fresh live-interval control. Both variants trained on the same K0 and K1
inputs and used their LTO-off profiles for both device-LTO builds. Each
timed generation matched the independent stock assembly.

[Plain timings](plain-summary.tsv) · [BOLT timings](bolt-summary.tsv) ·
[BOLT repeat with a fresh control](bolt-repeat-summary.tsv)

The paired medians below use the freshly trained control for BOLT
and the same-core repeat for the plain comparisons.
Positive values mean the stacked rebuild took less CPU time. The linked
tables include absolute times and 95% paired intervals for all K0 prefetch
settings.

| Device LTO | Host BOLT | K0 prefetch 2 | K1 |
| --- | --- | ---: | ---: |
| Off | Off | −0.99 ms | −1.01 ms |
| Off | On | +0.23 ms | +0.30 ms |
| On | Off | −0.95 ms | −1.24 ms |
| On | On | +0.75 ms | +0.72 ms |

The two BOLT comparisons showed a positive paired interval for K0
prefetch 0 and K1 with device LTO on. K0 prefetch 0 saved 0.81–1.16 ms
and K1 saved 0.72–1.99 ms. The other BOLT results varied between
control profiles.

The first plain run had gains with device LTO off. The two plain
repeats showed slowdowns of 0.65–1.56 ms in all eight configurations,
including the repeat on the first run's timing core.
[Plain repeat on CPU 0](plain-repeat-summary.tsv) ·
[Same-core plain repeat on CPU 4](plain-same-core-summary.tsv)

## What the host profile showed

Before BOLT, the host symbol for `computeKnownBitsFromOperator` was
19,390 bytes in the Clang rebuild and 22,566 bytes in the SDK build.
The BOLT sampling run used 48 matched invocations per executable,
kernel and LTO setting. Known-bit query samples fell in three of the
four sampled cases. The whole-generator timings include host linking
and BOLT layout effects.
[Named sample groups](profile-groups.tsv) ·
[Sampler source](../gfx90a-after-wait-profile-20261216/sample-cpu.c)

## Correctness checks

The stacked rebuild and both BOLT configurations matched complete
stock assembly, assembled ELF, and linked HSACO, including repeated
generation, the wait audit, and the launch ABI. The standalone matrix
also covers the freshly trained BOLT control.

Direct checks compared 2,034 known-bit queries against the SDK
implementation. Another 31 comparisons matched full assembly, ELF,
and HSACO across gfx90a, gfx942, gfx950, and gfx1100. Both LTO builds
passed all 12 LLVM CPU tests.

[Standalone artifact parity](parity.tsv) · [Known-bit parity](knownbits-parity.tsv) ·
[Cross-target parity](cross-targets.tsv)

The two unoptimized CMake executables were byte-identical to the
standalone rebuilds. CMake reused the verified BOLT artifacts and
independently checked all seven variants. All 112 comparisons matched
stock assembly, ELF and HSACO. [CMake parity](cmake-parity.tsv)

The full CMake run used 16 rounds per configuration. K1 with BOLT
and device LTO on saved 1.00 ms by paired median, with a 95% paired
interval of 0.37–1.85 ms. The other 15 CMake intervals included zero.
The focused repeats above used 64 rounds to compare the two rebuilds
directly.
[CMake timing summary](cmake-summary.tsv) · [Raw CMake timings](cmake-timings.tsv)

## Reproduce with CMake

Use the two existing paired device-LTO builds and the full pinned LLVM
source tree. Enable the stacked variant in both builds.

```sh
for build in "$build_off" "$build_on"; do
  cmake -B "$build" -DTL_LLVM_REBUILD_LIVE_INTERVAL=ON \
    -DTL_LLVM_REBUILD_VALUE_TRACKING=ON
done
taskset -c "$timing_cpu" cmake --build "$build_on" --target gfx90a-register-analysis
```

Compare `rebuilt-live-interval` with `rebuilt-value-tracking` in the
timing output. [Paired build setup](../../README.md#both-register-analysis-patches-in-one-bolt-build)
