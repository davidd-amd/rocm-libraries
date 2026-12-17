# K0 prefetch 0 timing regression

The original 2.16 ms slowdown disappeared when every measurement ran on
a single CPU. The two register-table patches were tested individually
and together. All three builds improved the paired median in both batches.
The benchmark now pins
the timing process to one CPU so every sampled generator inherits the
same affinity.

The original run allowed CPUs 2 and 3. Their reported maximum
frequencies are 5.09 and 3.51 GHz. In 32 paired runs of the same
combined executable with the same K0 input, CPU 3 used **61.69 ms
more CPU time** by paired median. The assembly matched in every run.
The original timing record contains the paired CPU times. Its
95% paired interval for the reported slowdown included zero. The [original run](../gfx90a-llvm-combined-registers-20261216/README.md)
reports the timing interval. The replay provides the per-process
residency evidence.

A mixed-affinity replay sampled CPU residency every millisecond using
CPU time as the clock. CPUs 4 and 5 have the same respective
frequency ceilings as CPUs 2 and 3. When the combined executable spent
most of a pair on the slower core and the stock control spent most
of it on the faster core, the combined executable took 97.87 ms more.
With the CPU placements reversed in another pair, it took 63.69 ms
less. Every sampled invocation preserved the stock assembly.

## Isolate the patch effect

Both 36-pair batches used CPU 4, device LTO on and BOLT off. The
control for the table is the build with liveness and intervals applied.
Each candidate used identical inputs and matched stock LLVM assembly.
The alias-only executable links patched `MCRegisterInfo.cpp` and stock
`TargetRegisterInfo.cpp`. The superclass-only executable links stock
`MCRegisterInfo.cpp` and patched `TargetRegisterInfo.cpp`. Both link the
liveness and interval objects from the combined CMake target.

| Register-table changes | Batch 1 paired saving | Batch 2 paired saving |
| --- | ---: | ---: |
| Alias mask only | 1.22 ms | 1.39 ms |
| Superclass composition only | 0.46 ms | 0.18 ms |
| Both table patches | 1.45 ms | 1.86 ms |

Across the same two batches, the full patch set saved 3.00 and 3.22 ms
versus the final wait adapter with stock LLVM register code. Liveness
alone and liveness with intervals were included as controls.

Two source alternatives were tested on the same core. The alias
alternative collects unique IDs as it marks them, then sorts the
unique list. The superclass alternative avoids storing intermediate
compositions. Each individual alternative increased the paired median
in both batches. Applying both alternatives together produced two timing
intervals that included zero. The source alternatives remain experiments.

[Core comparison](core-control.tsv) · [Mixed-core replay](mixed-core.tsv) ·
[Isolation batch 1](isolate-0-summary.tsv) · [Isolation batch 2](isolate-1-summary.tsv) ·
[Source alternatives batch 1](fixes-0-summary.tsv) · [Source alternatives batch 2](fixes-1-summary.tsv) ·
[Alias alternative](alias-collect.patch) · [Superclass alternative](classes-reorder.patch)

## Pinned K0 and K1 rerun

The CMake benchmark inherited CPUs 2 and 3 from the caller and selected
CPU 2 for timing. The generator binaries were built from
`dba4438f9f6`. K0 prefetch 0 with device LTO on and BOLT off saved
**6.24 ms** versus the final wait adapter with
stock LLVM register code. The 95% paired interval for the saving was
+1.97 to +9.71 ms.

| gfx90a request | Device LTO | BOLT off median / saving | BOLT on median / saving |
| --- | --- | ---: | ---: |
| K0 prefetch 0 | On | 88.17 ms / +6.24 ms | 69.43 ms / +3.26 ms |
| K0 prefetch 0 | Off | 88.31 ms / +3.81 ms | 71.10 ms / +2.77 ms |
| K0 prefetch 1 | On | 90.26 ms / +2.85 ms | 70.66 ms / +3.24 ms |
| K0 prefetch 1 | Off | 92.24 ms / +4.70 ms | 76.60 ms / +2.96 ms |
| K0 prefetch 2 | On | 84.89 ms / +3.72 ms | 75.98 ms / +3.97 ms |
| K0 prefetch 2 | Off | 120.47 ms / +1.45 ms | 86.56 ms / +5.56 ms |
| K1 | On | 84.89 ms / +3.93 ms | 75.65 ms / +4.29 ms |
| K1 | Off | 88.73 ms / +4.09 ms | 89.39 ms / +3.15 ms |

Each cell shows the combined executable’s median CPU time and its
median saving from the paired control. The full matrix used 32 pairs
per configuration and all four variants in randomized order. Fresh
BOLT profiles were trained for each variant and applied across both
device-LTO builds. All 64 independent stock LLVM assembly, ELF, HSACO
and repeat checks passed. The benchmark also verified launch ABI and
machine wait decisions and compared the full assembly from every timed
invocation.

Reproduce the run using the existing CMake configuration for
[register analysis](../../README.md#both-register-analysis-patches-in-one-bolt-build).
Constrain the timing CPU with `taskset -c <cpu>`.

[Paired results](summary.tsv) · [Raw pinned timings](timings.tsv) ·
[Full artifact hashes](parity.tsv)
