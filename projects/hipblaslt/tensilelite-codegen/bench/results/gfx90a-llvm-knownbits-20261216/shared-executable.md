# Known bits in one executable per LTO setting

A follow-up put the eager and lazy versions of the operator analysis in
the same executable, with a separate switch for the context guard.
Without BOLT, the early context guard and narrower temporary scope
both showed mixed optimizer and total CPU timings. The larger gains in
the separately linked BOLT experiment therefore need a controlled BOLT
comparison before they can be attributed to fewer optimizer operations.

Times cover 16 paired rounds for each of K0 prefetch 2 and K1, with a
separate 16-round measurement around IR optimization. All 32 parity
checks matched stock assembly, ELF and linked code objects and
repeated exactly.

[CPU timings](shared-executable-time.tsv) · [Parity](shared-executable-parity.tsv)

## Same executable with fresh BOLT

The control, the two individual changes and the combination run in
the same BOLT-optimized executable within each device-LTO setting. The BOLT profile was trained on K0
prefetch 2 and K1 with all four modes active in separate invocations.
This controls the linked code layout when switching modes. Switching
modes itself introduces a runtime branch in the probe.

| gfx90a request | Device LTO | IR optimizer saving | Full command saving |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | On | -0.04 ms | -0.26 ms |
| K0 prefetch 2 | Off | -0.08 ms | -0.21 ms |
| K1 | On | -0.14 ms | -0.03 ms |
| K1 | Off | -0.09 ms | +0.08 ms |

Positive values mean less CPU time for both changes together. There
were 40 full-command timing pairs and 24 IR-optimizer timing pairs
per case. All 32 full artifact comparisons passed for K0 prefetch 0,
1 and 2 and K1. Assembly, ELF, linked HSACO and a repeat run matched
independent stock LLVM.

All eight bootstrap intervals for the combined change included zero.
The earlier separate-executable timings measure code layout effects
alongside the algorithm changes. The two source changes remain
experiments.

[Paired BOLT results](shared-bolt-summary.tsv) ·
[Raw BOLT timings](shared-bolt-timings.tsv) ·
[Full parity](shared-bolt-parity.tsv)
