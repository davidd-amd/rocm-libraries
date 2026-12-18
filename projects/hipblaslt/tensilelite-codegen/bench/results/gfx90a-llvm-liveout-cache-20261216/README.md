# Caching predecessor live-out lookups

The cache reduced register-coalescing time in all four
gfx90a requests with device LTO on. The complete sparse-alias generator
showed mixed results. With BOLT enabled, two LTO-on K0 cases improved, while LTO-off K1 took longer. The cache
remains an experiment.

## What LLVM did less often

When LLVM extends a merged live range, it asks which value was live
at the end of each predecessor block. Consecutive requests often
refer to the same segment of the old live range, which is immutable
during this walk. The patch keeps the last segment and checks whether
the new block end falls inside it before looking up the previous slot
and searching the range again. It hit on roughly 79–84% of requests.

[Lookup counts](cache-counts.tsv) · [Patch to LiveIntervals.cpp](LiveIntervals.patch)

The patch applies after the
[sparse predecessor patch](../gfx90a-llvm-cpu-batch-20261216/sparse-interval-predecessors.patch)
on ROCm LLVM `f58b06dce1f9`.

## What the measurements and checks proved

Full-generation measurements used 64 interleaved pairs per case.
The same-binary comparison used 52 pairs per case and put the variants
in one executable to reduce differences from linking and BOLT layout.
[Full parity](full-parity.tsv) · [Cross-target parity](cross-target-parity.tsv)
[gfx1100 parity](gfx1100-parity.tsv)
