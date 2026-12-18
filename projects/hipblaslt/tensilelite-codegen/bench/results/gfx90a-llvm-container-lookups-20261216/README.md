# LLVM pointer and folding set lookups

The combined patch produced **mixed CPU timings**. With BOLT off, K0 prefetch 2 took less CPU time with device LTO off and more with device LTO on. The patch remains an experiment.

Positive values are CPU time saved by paired median. Each row used 48
pairs per request on one logical CPU. The BOLT tests optimized the
control and candidate from their respective training profiles.

The patch avoids tombstone checks during pointer-set insertions
with no removed entries. It also rehashes entries into the first
empty destination bucket and returns immediately from a folding-set
lookup when its bucket is empty. The first K0 prefetch-0 input
exercised about 69,800 tombstone-free insertions and 14,100 empty-bin
folding-set lookups. The pointer-set probes checked the chosen bucket
against the stock search.
[Operation counts](operation-counts.txt) · [Patch](container-lookups.patch)

The direct driver exercised 1.2 million randomized operations across
three initial pointer-set sizes and one folding set. All 32 full
generator comparisons matched stock LLVM assembly, ELF, linked HSACO,
and repeat generation. The benchmark also checks the launch ABI and
LLVM wait decisions.
[Direct driver](container-check.cpp) · [Driver output](direct-check.txt)
[Artifact hashes](artifact-parity.tsv)

Source baseline is ROCm LLVM `f58b06dce1f9`. Both executables include
the established register overlays and the final wait adapter.
