# Training BOLT across all four gfx90a requests

Adding K0 prefetch 0 and 2 to the BOLT training profile reduced
device-LTO-on CPU generation time for K0 prefetch 2 and K1 in both
batches. Intervals for every device-LTO-off request included zero in
both batches. The four-request profile remains an experiment.

| Request with device LTO on | 64 pairs on CPU 7 | 96 pairs on CPU 2 |
| --- | ---: | ---: |
| K0 prefetch 2 | 0.98 ms saved | 0.69 ms saved |
| K1 | 2.74 ms saved | 0.79 ms saved |

These are paired medians for the same sparse-alias host generator
optimized with two different profiles. Each timed run matched stock
LLVM assembly. Both profiles passed the eight full assembly, ELF,
linked HSACO, wait audit, launch ABI and repeatability checks.
[First batch](summary.tsv) · [Repeat](repeat-summary.tsv) · [Full parity](parity.tsv)

## What the profile changed

The usual BOLT target trains on the default K0 request and K1. For
the wider profile, the instrumented LTO-off executable ran K0
prefetch 0, 1, and 2 from the same YAML requests the benchmark uses,
plus K1 from `--emit-config k1`. Each request had one profile run.
The experiment merged all four profiles and used the same
`ext-tsp`, `hfsort` and cold splitting flags for both device-LTO builds.

For the LTO-on host binary, the wider profile gave BOLT data for
11,625 functions, up from 11,535. BOLT reordered blocks in 7,473
functions, up from 7,410. Changing the profile therefore affected
host binary layout while preserving all emitted GPU code bytes.
[Standard training workflow](../../README.md)
