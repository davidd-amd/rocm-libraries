# Register analysis with the compact wait adapter

The two LLVM register-analysis patches still save CPU time when
combined with the compact wait adapter. Across all eight gfx90a
request and device-LTO combinations, they saved **2.42–3.84 ms**
using BOLT 19.1.1.

The `gfx90a-register-analysis` target used the adapter from
`8a904597a8f`. Every executable used that adapter. The control
linked the original LLVM register-analysis source, and the other
variants linked the liveness patch or the liveness and interval
patches together. The estimate is the median of 12 paired
full-command timings per case and BOLT mode.

All 48 artifact checks passed in the CMake workflow. The three
versions covered K0 prefetch 0, 1 and 2 and K1 with device LTO on
and off and BOLT on and off. Generated assembly, assembled ELF,
and linked HSACO matched independent stock LLVM. The target also
checked the launch ABI, repeatability, and machine waits.

[Paired results](compact-wait-summary.tsv) ·
[Timing samples](compact-wait-timings.tsv) ·
[Artifact hashes and exact comparisons](compact-wait-parity.tsv)
