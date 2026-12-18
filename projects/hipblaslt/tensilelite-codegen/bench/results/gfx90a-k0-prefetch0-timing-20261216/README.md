# K0 prefetch 0 timing regression

The original slowdown disappeared when every measurement ran on
a single CPU. The two register-table patches were tested individually
and together. All three builds improved the paired median in both batches.
The benchmark now pins
the timing process to one CPU so every sampled generator inherits the
same affinity.

The original run allowed CPUs 2 and 3. Their reported maximum
frequencies are 5.09 and 3.51 GHz. In 32 paired runs of the same
combined executable with the same K0 input, CPU 3 used more CPU time by paired median. The assembly matched in every run.
The original timing record contains the paired CPU times. Its
95% paired interval for the reported slowdown included zero. The [original run](../gfx90a-llvm-combined-registers-20261216/README.md)
reports the timing interval. The replay provides the per-process
residency evidence.

A mixed-affinity replay sampled CPU residency every millisecond using
CPU time as the clock. CPUs 4 and 5 have the same respective
frequency ceilings as CPUs 2 and 3. When the combined executable spent
most of a pair on the slower core and the stock control spent most
of it on the faster core, the combined executable took longer.
With the CPU placements reversed in another pair, it took less time. Every sampled invocation preserved the stock assembly.

## Isolate the patch effect

Both 36-pair batches used CPU 4, device LTO on and BOLT off. The
control is the build with liveness and intervals applied.
Each candidate used identical inputs and matched stock LLVM assembly.
The alias-only executable links patched `MCRegisterInfo.cpp` and stock
`TargetRegisterInfo.cpp`. The superclass-only executable links stock
`MCRegisterInfo.cpp` and patched `TargetRegisterInfo.cpp`. Both link the
liveness and interval objects from the combined CMake target.

Across the same two batches, the full patch set reduced CPU time versus the final wait adapter with stock LLVM register code. Liveness
alone and liveness with intervals were included as controls.

Two source alternatives were tested on the same core. The alias
alternative collects unique IDs as it marks them, then sorts the
unique list. The superclass alternative avoids storing intermediate
compositions. Each individual alternative increased the paired median
in both batches. Applying both alternatives together produced two timing
intervals that included zero. The source alternatives remain experiments.

[Core comparison](core-control.tsv) · [Mixed-core replay](mixed-core.tsv)
[Alias alternative](alias-collect.patch) · [Superclass alternative](classes-reorder.patch)

## Pinned K0 and K1 rerun

The CMake benchmark inherited CPUs 2 and 3 from the caller and selected
CPU 2 for timing. The generator binaries were built from
`dba4438f9f6`. K0 prefetch 0 with device LTO on and BOLT off used less CPU time than the final wait adapter with
stock LLVM register code. The 95% paired interval favored the patch set.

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

[Paired results](summary.tsv)
[Full artifact hashes](parity.tsv)
