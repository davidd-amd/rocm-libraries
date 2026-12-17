# gfx90a host code generation after BOLT

Recompiling LLVM's pinned `LiveInterval.cpp` with the existing host flags
saved **0.68–1.06 ms** in all eight BOLT-enabled cases in the 64-round
CMake repeat. The generator output matched stock LLVM throughout.
The rebuild is available as an opt-in benchmark variant.

## Where CPU time went

The profile sampled 640 fresh generator processes using the combined
register-analysis build and the native wait adapter. It covered K0
prefetch 0, 1, and 2 and K1 with device LTO on and off. Every sampled
assembly matched stock LLVM.

| Named functions | Samples | Share of all samples |
| --- | ---: | ---: |
| Live intervals, live ranges and register coalescing | 3,677 | 7.29% |
| Live-range lookup, included in the preceding row | 837 | 1.66% |
| Known-bit queries | 2,191 | 4.34% |
| Register alias cache lookup | 482 | 0.96% |
| SelectionDAG pattern matcher | 374 | 0.74% |

The 50,428-sample denominator includes 4,621 samples outside the mapped
generator symbols. The profile groups samples by named function. The sampler records the
current instruction at one-millisecond CPU intervals.
[Sample counts by request](profile-groups.tsv) · [Top symbols](top-symbols.tsv) ·
[Sampler source](../gfx90a-after-wait-profile-20261216/sample-cpu.c)

## What changed

The opt-in CMake variant compiles the pinned LLVM
`LiveInterval.cpp` with the host compiler flags already used for the
register-analysis overlays. It links that object into the combined
register build ahead of the SDK archive. The lookup uses the original
LLVM source. The timing comparison measures the complete rebuilt
executable, including its layout and BOLT profile.

The paired rebuild comparison used 48 interleaved rounds per request
and device-LTO setting on a Ryzen AI 7 PRO 350. The runs used host
Clang 20.1.2, BOLT 19.1.1, and the ROCm 7.2.4 LLVM SDK. With
BOLT, paired medians improved in all eight cases. Without BOLT, the four device-LTO-off cases improved and the
four device-LTO-on intervals included zero.

| Request | Device LTO | BOLT median CPU saving | No-BOLT median CPU saving |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | Off | 2.88 ms | 1.87 ms |
| K0 prefetch 2 | On | 2.68 ms | −2.56 ms |
| K1 | Off | 3.11 ms | 2.21 ms |
| K1 | On | 3.08 ms | −0.28 ms |

Before BOLT, the SDK's `LiveRange::find` spills the query slot to the
stack and calls a separate `std::partition_point` function. Host Clang
inlines that search and resolves the numeric query slot once, before
the loop. Both builds start from the same LLVM source.

The paired sampling repeat saw 27–42% fewer samples attributed to
live-range lookup on K0 prefetch 2 and K1. Compiler inlining and layout
can change which symbol gets a sample. The paired CPU timings measure
the effect on the complete generation request.

[Rebuild timings with BOLT](rebuild-bolt-summary.tsv) ·
[Rebuild timings without BOLT](rebuild-plain-summary.tsv) ·
[Paired profile](rebuild-profile-groups.tsv)

The focused repeat timed the two CMake-built executables for 64
interleaved pairs on one CPU per BOLT setting. With BOLT on, all
eight paired intervals showed savings. With BOLT off, paired medians
saved 0.39–1.05 ms and seven of eight intervals showed savings.
[CMake repeat with BOLT](cmake-repeat-bolt-summary.tsv) ·
[CMake repeat without BOLT](cmake-repeat-plain-summary.tsv)

The two training runs started from byte-identical unoptimized host
executables. Their optimized `.text` sections differed. Timing the
two trained executables directly found a 0.64 ms difference for K1
with device LTO off. The other seven intervals included zero.
[Training repeat timings](bolt-training-summary.tsv) ·
[Optimized text hashes](bolt-training-text.tsv)

To reproduce the comparison, provide the full source tree at ROCm LLVM
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The new variant checks
the source and its private headers `LiveRangeUtils.h` and
`RegisterCoalescer.h` against that pin. Use the existing device-LTO-on
and device-LTO-off build directories.

```sh
for build in "$build_off" "$build_on"; do
  cmake -B "$build" -DTL_LLVM_REGISTER_TABLES=ON \
    -DTL_LLVM_REBUILD_LIVE_INTERVAL=ON
done
taskset -c "$timing_cpu" cmake --build "$build_on" --target gfx90a-register-analysis
```

Compare `combined` and `rebuilt-live-interval` in the timing table.
The CMake run compared six variants, four requests, and both settings
of BOLT and device LTO. All 96 cases matched independent stock artifacts
and their own repeated assembly output.
Across 24 rounds per configuration, BOLT paired medians saved
0.44–1.42 ms, with six of eight intervals above zero. Without BOLT,
paired medians saved 0.01–0.97 ms, with three of eight intervals
above zero.
[CMake timing summary](cmake-summary.tsv) · [Raw CMake timings](cmake-timings.tsv)
[CMake parity](cmake-parity.tsv) ·
[Baseline CMake setup](../../README.md#both-register-analysis-patches-in-one-bolt-build)

## What the search experiments showed

The lookup ran about 190,000–280,000 times per request. It searched
four segments or fewer in about 52–72% of calls. The alternatives
tested the first and last segment before binary search, a linear scan
for short ranges, a binary search with uniform steps, and a fixed
sequence of comparisons for short ranges. Each used the same local
rebuild as its control.

With BOLT, the linear scan and fixed sequence each showed a saving
interval in one of eight cases. The endpoint and uniform-step searches
showed zero cases with a saving interval. The option uses the original
lookup based on those results.

[Search trials with BOLT](bolt-summary.tsv) · [Search trials without BOLT](plain-summary.tsv) ·
[Fixed comparisons with BOLT](small-sums-bolt-summary.tsv) ·
[Fixed comparisons without BOLT](small-sums-plain-summary.tsv) ·
[Endpoint patch](edges.patch) · [Linear patch](short.patch) ·
[Uniform-step patch](uniform.patch) · [Fixed-comparison patch](small-sums.patch)

The instrumented boundary checks also counted comparisons when applied
only above six different segment counts. For every request, each
threshold added comparisons. This explains why boundary frequency alone
gave a poor prediction for the proposed fast path.
[Lookup counts](search-counts.tsv) · [Comparison counts](comparisons.tsv) ·
[Threshold comparison counts](boundary-deltas.tsv)

The direct check used LLVM slot indices from AMDGPU and x86 MIR. It
compared the returned iterator with a linear search across empty ranges,
gaps, and segment ends. Every tested generator matched independently
generated stock assembly, ELF and HSACO. Each candidate repeated the
assembly and passed the wait and launch ABI checks.
[Direct checks](direct-checks.tsv) · [Artifact parity](parity.tsv)


The original source rebuilt with the host compiler also passed 31
artifact comparisons across gfx90a, gfx942, gfx950, and gfx1100,
including both gfx90a scheduler controls. Both device-LTO builds
passed all 12 LLVM CPU tests.
[Cross-target parity](rebuild-cross-targets.tsv)
