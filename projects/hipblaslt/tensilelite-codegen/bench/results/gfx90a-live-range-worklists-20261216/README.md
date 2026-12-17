# Live-range worklist CPU results

The fused live-range update eliminated **32,012–58,816 searches per
generation**. Every BOLT timing interval still included zero. A block
lookup cache found **zero hits**. Both changes remain experiments.

## What LLVM did

During register coalescing, LLVM extends each virtual register’s live
range to cover its uses. If the existing range has no value to extend
in the block, LLVM inserts a segment from the block start up to the
use. Both operations search the ordered segment list. At an insertion
site, the preceding segment ends at or before the block start. The
search for the use and the search for the block start therefore return
the same insertion position. The fused update uses that position once.

The other experiment reused the most recent basic block when LLVM had
to resolve a slot with no corresponding machine instruction. There
were 3,612–5,443 such lookups per request and no repeat hits in that
cache. [Operation counts](operations.tsv)

## CPU generation time

Positive numbers show milliseconds saved. Each BOLT comparison used
48 interleaved pairs on CPU 4 with fresh, separate host BOLT profiles
for the control and candidate. The control recompiled the same two
LLVM source files under the same flags and retained the existing four
register patches. The reported intervals are 95% paired bootstrap intervals.

| Device LTO | K0 prefetch 0 | K0 prefetch 1 | K0 prefetch 2 | K1 |
| --- | ---: | ---: | ---: | ---: |
| Off | +0.12 ms | −0.86 ms | +0.25 ms | −0.11 ms |
| On | +0.69 ms | +0.45 ms | +1.79 ms | +0.42 ms |

The same-executable probe, with 24 BOLT pairs per case, also had
intervals crossing zero in all eight comparisons. The separate
host builds without BOLT had positive paired medians across all eight
requests in 32 rounds. The interval excluded zero only for K0
prefetch 2 with device LTO on. Other builds and checks shared the
host during the non-BOLT timing run.
[Clean BOLT samples](fused-bolt-timing.tsv) · [Paired intervals](fused-bolt-summary.tsv) ·
[Same-executable BOLT samples](probe-bolt-timing.tsv) · [Paired intervals](probe-bolt-summary.tsv) ·
[Plain host samples](fused-plain-timing.tsv) · [Paired intervals](fused-plain-summary.tsv)

## Correctness

- The direct driver exercised 25,000 randomized updates each on
  vector-backed and set-backed live ranges. It compared the returned
  value and every resulting segment with LLVM’s separate extend and
  insert operations. [Driver](range-direct.cpp) · [Results](range-direct.tsv)
- All 48 comparisons matched machine IR immediately after register
  coalescing, complete assembly, assembled ELF and linked HSACO. LLVM’s
  machine and coalescing verifiers also ran. The matrix covers K0
  prefetch 0, 1 and 2 and K1 on gfx90a, K0 on gfx942, and K0, K1 and the
  16×16 control on gfx950, with device LTO on and off. [Artifact hashes](machine-parity.tsv)
- The clean BOLT executables passed launch ABI and wait-decision checks,
  linked code-object parity and repeat generation on gfx90a. Each timed
  invocation also compared its full assembly with independent stock LLVM.

The starting application revision was `b5606623d94`. The two experiment
patches apply to ROCm LLVM `f58b06dce1f9` after applying the existing
predecessor bit-vector patch. [Fused update](fused.patch) ·
[Block cache](cache.patch) · [Predecessor patch](../gfx90a-llvm-cpu-batch-20261216/sparse-interval-predecessors.patch)

## Profile after the register patches

The BOLT control and four-patch executable each ran 100 fresh processes
per request for K0 prefetch 2 and K1, with device LTO on and off. A 1 ms
CPU sampler grouped the program counter by symbol. Every invocation
matched stock assembly. Live-range search and known-bit analysis remained
among the largest named groups, while the live-variable block scan
accounted for a much smaller share in the patched executable. The
fraction in each group describes sampled instruction locations.
[Sample counts and percentages](profile-groups.tsv)
