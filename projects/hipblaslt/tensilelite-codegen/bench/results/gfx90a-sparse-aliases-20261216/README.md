# Sparse LLVM register alias lookup

The sparse alias build matched stock LLVM across all 80 checks in
each of two CMake runs. Both runs covered every gfx90a K0 prefetch mode
and K1 with BOLT and device LTO on and off. The repeatable timing gain
was K0 prefetch 0 with both disabled, saving 1.13–1.31 ms by paired
median. Other timing results varied by run, so the sparse path remains
opt-in.

| CMake comparison | Cases with a positive timing interval | Cases with a negative interval |
| --- | --- | --- |
| Initial, CPU 2 | BOLT off, LTO off, K0 prefetch 0 and 1 | None |
| Warm repeat, CPU 6 | BOLT off, LTO off, K0 prefetch 0 and 2 | BOLT off, LTO on, K0 prefetch 1 |

The warm run reused all five BOLT artifact sets in 0.21–0.28 s per
variant. The ten optimized host binaries and all 80 parity rows had
the same hashes across the two runs.

[Full parity](cmake-parity.tsv) · [Initial estimates](cmake-summary.tsv) ·
[Warm estimates](warm-cmake-summary.tsv) · [Warm cache hashes](warm-cache-artifacts.tsv)

## What changed

LLVM builds a cached, ordered list of physical register aliases on the
first lookup of a register. The combined build marks aliases in a
full bit vector, counts the marked bits, and emits the list in register
order. The sparse version also records which 64-bit words contain
any marks. It initializes, counts, and emits only those words. On
gfx90a, about 4.2% of the possible words contained aliases. The list
retains LLVM’s ordering and its final entry for the input register.
[Operations](alias-word-counts.tsv) · [Source patch](alias-sparse-words.patch)

The code uses LLVM’s `SmallVector` for the word storage and occupancy
marks. The 384-word inline buffer covers these AMDGPU tables.
Larger tables use the vector’s heap storage. The patch applies to
ROCm LLVM `f58b06dce1f9` after the combined build’s
[alias mask patch](../gfx90a-llvm-register-tables-20261216/alias-local.patch).

## What the checks proved

- The alias query driver matched all ordered entries and sampled
  superclass results on gfx90a, gfx942, gfx950, and x86-64. The modified
  source also passed this comparison under AddressSanitizer and
  UndefinedBehaviorSanitizer with leak detection disabled. Reducing
  the test build's inline capacity to one word forced the AMDGPU
  scratch vectors onto the heap and passed the same comparisons.
  [Direct queries](direct-aliases.tsv) · [Sanitizer results](sanitizers.txt) ·
  [Heap fallback](heap-fallback.txt)
- Another 31 CPU comparisons matched full assembly, assembled ELF,
  and linked HSACO. Those covered four GPU targets, the YAML prefetch
  settings, both gfx90a scheduler options, and the supported
  device-LTO settings. [Cross-target hashes](cross-target-parity.tsv)
- An exhaustive first lookup of every register cost 2.85–3.63 ms
  less by paired median on the three tested AMDGPU target tables.
  The measurement includes hashing the returned entries. A second
  sweep reuses the populated cache. [Direct measurements](direct-timings.tsv)
- Interleaved BOLT profiles recorded fewer samples in alias lookup in
  each of four cases. These were K0 prefetch 2 and K1 with device LTO
  on and off. Each control and candidate invocation matched the stock
  assembly. [Profile counts](alias-profile.tsv)

The standalone measurements used 64 pairs on CPU 4 for each K0
prefetch and K1 request with device LTO on and off. Both candidates
used the same compile flags and fresh BOLT profiles. Every timed
invocation matched the entire stock assembly.
[Standalone BOLT results](standalone-bolt-summary.tsv) ·
[Standalone plain results](standalone-plain-summary.tsv)

## Clean builds and the default configuration

Two fresh build directories compiled stock and sparse-alias generators,
one with device LTO on and one with it off. With BOLT both on and off,
all 16 checks repeated the assembly and matched the earlier stock
assembly, ELF and linked HSACO. Turning sparse aliases off in both
directories restored the four-variant CMake target list. In this
configuration the combined build passed all eight unoptimized stock
comparisons again.

[Clean-build parity](clean-build-parity.tsv) ·
[Default-off parity](default-off-parity.tsv)

## Follow-up measurements

A single-executable comparison kept the same linking and BOLT layout for
both alias algorithms and found four cases with positive timing intervals.
Two alternative ways of initializing the sparse words or writing the
results showed mixed timings. [Measurements and patches](refinements/README.md)

## Reproduce the CMake comparison

Enable `TL_LLVM_SPARSE_ALIASES=ON` alongside
`TL_LLVM_REGISTER_TABLES=ON` in both companion builds. Run the
existing `gfx90a-register-analysis` target. Its timing table includes
a `sparse-aliases` column beside `combined`. Both use the same register
classes, liveness, interval and wait code.
[Build instructions](../../README.md#both-register-analysis-patches-in-one-bolt-build)
