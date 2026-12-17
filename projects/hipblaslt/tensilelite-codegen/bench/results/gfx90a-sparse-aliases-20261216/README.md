# Sparse LLVM register alias lookup

The sparse alias build matched stock LLVM in all 80 checks across
the five CMake variants, including every K0 prefetch mode and K1
with BOLT and device LTO on and off. The CMake timings show a clear
1.25–1.31 ms CPU saving for K0 prefetch 0 and 1 with both disabled.
The other CMake timing intervals include zero. The larger savings
seen in standalone builds did not carry through consistently.

[Full parity](cmake-parity.tsv) · [Paired medians and intervals](cmake-summary.tsv) ·
[Raw timings](cmake-timings.tsv) · [Timing context](cmake-cpu-context.tsv)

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

## Reproduce the CMake comparison

Enable `TL_LLVM_SPARSE_ALIASES=ON` alongside
`TL_LLVM_REGISTER_TABLES=ON` in both companion builds. Run the
existing `gfx90a-register-analysis` target. Its timing table includes
a `sparse-aliases` column beside `combined`. Both use the same register
classes, liveness, interval and wait code.
[Build instructions](../../README.md#both-register-analysis-patches-in-one-bolt-build)
