# gfx950 K0 shares A and B across wave fragments

**The 64×64 K0 tile uses four 16×16 output fragments per wave.**
On the aligned rocJitsu case it uses half the workgroups and 29% fewer
wave instructions than the 32×64 tile with the same prefetch and
transposing B reads. It uses more vector registers and LDS per workgroup.
On MI355X, the 64×64 prefetch-1 tile took 30.52% less GPU time
than the 32×64 prefetch-1 tile on 4096³.
[MI355X timings and counters](../gfx950-k0-wave-fragments-hardware-20261217/README.md)

| 64×128×224, prefetch 1, transposing B loads | 32×64 | 64×32 | 64×64 |
| --- | ---: | ---: | ---: |
| Workgroups / waves | 4 / 16 | 4 / 16 | 2 / 8 |
| Wave instructions | 25,136 | 23,904 | 17,768 |
| MFMA instructions | 224 | 224 | 224 |
| LDS instructions | 1,008 | 784 | 672 |
| Vector registers per thread | 96 | 92 | 128 |
| LDS per workgroup | 14,592 B | 14,656 B | 24,960 B |

All three profiles use 256 threads, MFMA32, 8-byte B padding and
the pinned AMD LLVM backend at O2 with device LTO off. Each wave in the
32×64 profile reuses its A fragment across two columns of output.
The 64×32 profile reuses its B fragment across two rows. The 64×64
profile does both. The configuration specifies the row and column
fragment counts. The same LLVM builder loads each A or B fragment
once and uses it in the matching MFMA calls and output stores.

For 64×64, prefetch 0, 1 and 2 use 116, 128 and 144 VGPRs respectively
with transposing B reads. The compiler can keep more data live with
longer lookahead. These resource counts and the trace describe what is
available to time on hardware.

## Checks

- All 82 images link for gfx950 with the original 176-byte argument
  layout. The matrix includes prefetch depths 0–2, both LTO settings,
  both B read methods and two B padding settings. Fourteen prior
  configurations reproduced their assembly, objects and code objects
  exactly.
- The [rocJitsu summary](rocjitsu-profiles.tsv) contains 328 verified
  dispatches against CPU GEMM and D padding. All 48 new 64-row images
  also pass ten extended cases and the static wait checker. The extended
  cases cover strided and pointer-array batches, edge tiles, K tails,
  stagger and alpha-zero handling. A deliberately wrong second-batch
  address is detected for each image.
- The linked-IR replay checks output coordinates and both split-K
  workspace schedules for the larger tiles. Each tested prefetch
  depth also reproduces its own assembly.

[Build the tile and prefetch matrix](../../README.md#compare-gfx950-k0-wave-fragments)
