# LLVM register patches with the final gfx90a wait adapter

The [single-core rerun](../gfx90a-k0-prefetch0-timing-20261216/README.md)
investigates the prefetch 0 timing and records the new full matrix.

All **64** artifact comparisons passed. This includes all four host
executables, device LTO on and off, host BOLT on and off, and gfx90a
K0 at prefetch 0, 1 and 2 and K1. The comparison used the CPU
generation command and checked the full emitted assembly, assembled ELF,
linked HSACO and repeat generation against the independent stock LLVM
generator. Machine waits and the launch ABI also passed.

| Paired CPU savings | BOLT off | BOLT on |
| --- | ---: | ---: |
| All register patches | -2.16 to +5.16 ms | +3.04 to +4.89 ms |
| Register tables added to liveness and intervals | -2.94 to +2.86 ms | +0.30 to +1.30 ms |

A positive saving means the change used less CPU time. For each row,
the range spans the eight paired medians across four requests and two
device-LTO builds.

For all register patches, BOLT off had 6/8 timing intervals above zero. BOLT on had 8/8 timing intervals above zero.

For the incremental table comparison, BOLT off had 4/8 timing intervals above zero. BOLT on had 3/8 timing intervals above zero.

| gfx90a request | Device LTO | BOLT off median / saving | BOLT on median / saving |
| --- | --- | ---: | ---: |
| K0 prefetch 0 | On | 83.45 ms / -2.16 ms | 72.42 ms / +3.14 ms |
| K0 prefetch 0 | Off | 84.49 ms / +3.28 ms | 68.94 ms / +3.78 ms |
| K0 prefetch 1 | On | 81.09 ms / +3.26 ms | 71.91 ms / +3.04 ms |
| K0 prefetch 1 | Off | 79.75 ms / +5.16 ms | 70.81 ms / +4.06 ms |
| K0 prefetch 2 | On | 86.08 ms / +3.83 ms | 79.45 ms / +3.74 ms |
| K0 prefetch 2 | Off | 88.19 ms / +3.87 ms | 77.80 ms / +4.89 ms |
| K1 | On | 86.39 ms / +4.49 ms | 80.93 ms / +4.38 ms |
| K1 | Off | 91.67 ms / +3.71 ms | 83.01 ms / +4.50 ms |

The first number in each cell is the combined executable’s median CPU
time. The second is the median saving calculated within each paired
round.

## What was compared

Every timing build used the final wait adapter from the pulled branch at
`31fb42236e7`. The timing control recompiles the original liveness,
interval and register-table translation units with the same flags as the
candidates. The liveness and interval candidate supplies the control
for the incremental comparison with the register-table changes. The
combined variant adds the local alias mask and cached superclass
composition. The byte comparisons use the standalone stock LLVM
generator as an independent reference.

The Release builds used Ubuntu Clang 20.1.2, the ROCm 7.2.4 LLVM
22.0.0git SDK and LLVM source revision
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The host was an
AMD Ryzen AI 7 PRO 350. BOLT 19.1.1 used its own profile for each
host executable, trained with device LTO off on K0 and K1 and
applied to both device-LTO builds. Timings used 32 paired rounds
per case, with the four variant orders randomized, and the table
records the medians and 95% paired bootstrap intervals. The runner
checked every timed assembly against the stock output.

The combined executable also matched full stock LLVM artifacts for
nine supported gfx942, gfx950 and gfx1100 pass-through requests in
each host BOLT mode, including the gfx950 16×16 control.

Enable `TL_LLVM_REGISTER_TABLES` in both configured LTO builds and
run the existing `gfx90a-register-analysis` target to reproduce the
matrix. [Build and run instructions](../../README.md#both-register-analysis-patches-in-one-bolt-build)

[Paired CPU results](summary.tsv) · [Raw samples](timings.tsv) ·
[Full artifact hashes](parity.tsv) · [Pass-through parity](cross-target-parity.tsv)
