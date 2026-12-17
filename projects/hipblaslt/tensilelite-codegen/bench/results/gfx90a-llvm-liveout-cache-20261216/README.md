# Caching predecessor live-out lookups

The cache saved 0.20–0.30 ms inside register coalescing in all four
gfx90a requests with device LTO on. The complete sparse-alias generator
showed mixed results. With BOLT enabled, two LTO-on K0 cases saved
about 0.64–0.67 ms, while LTO-off K1 took 0.72 ms longer. The cache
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

| Check | Result |
| --- | --- |
| Register coalescing, device LTO on | All four requests saved 0.20–0.30 ms in the instrumented pass. |
| Full generation, BOLT off | Four of eight intervals indicated savings of 0.53–1.07 ms. |
| Full generation, BOLT on | Two of eight intervals indicated savings. One indicated a regression. |
| Alternative caches in one BOLT binary | 15 of 16 measured intervals included zero. |
| Artifact and launch checks | All 16 full gfx90a checks matched stock assembly, assembled ELF, and linked HSACO. Repeated assembly matched too. |
| Machine IR after register coalescing | 51 comparisons matched across three variants and four targets. Full assembly, ELF, and HSACO also matched in those comparisons. |

Full-generation measurements used 64 interleaved pairs per case.
The same-binary comparison used 52 pairs per case and put the variants
in one executable to reduce differences from linking and BOLT layout.

[BOLT timings](bolt-summary.tsv) · [Plain timings](plain-summary.tsv) ·
[Coalescer timings](pass-summary.tsv) · [Same binary with BOLT](same-binary-bolt-summary.tsv) ·
[Same binary without BOLT](same-binary-plain-summary.tsv) ·
[Full parity](full-parity.tsv) · [Cross-target parity](cross-target-parity.tsv) ·
[gfx1100 parity](gfx1100-parity.tsv)
