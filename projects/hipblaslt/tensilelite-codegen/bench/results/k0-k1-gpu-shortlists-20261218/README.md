# K0 and K1 shortlist hardware campaign

## MI210 results

All 24 gfx90a shortlist images passed device correctness on a local
AMD Instinct MI210. The 20 K0 images passed five prefetch fixtures
and the 15 GEMM workloads against CPU GEMM and the installed
hipBLASLt, including output padding. All four grouped K1 images
passed packed and external launch routes on both the standard
three-record fixture and the skewed nine-record fixture. All 17
correctness and timing stages completed.
[Stage results](gfx90a-stages.tsv) · [Image provenance](gfx90a-provenance.tsv)

The K0 and K1 screens used 31 rounds. The confirmation passes used
101 rounds and ran as separate benchmark processes in the same
container allocation on the same MI210. K0 confirmation timed all
15 workloads. Grouped K1 also checked the outputs after timing.
The duplicate image in each group gives a control for run variation.
The installed hipBLASLt version code was `100500`, revision `8faffed0f`.
[Paired timing data](gfx90a-comparison.tsv) · [Selected library kernels](gfx90a-library.tsv)

| MI210 comparison | LLVM median GPU time | Paired change | Middle half of paired change |
| --- | ---: | ---: | ---: |
| K0 4096³, alternating publish vs hipBLASLt `16093` | 34.738 ms | +4.32% | +4.16% to +4.55% |
| K0 4096³, prefetch-0 direct LDS vs same-width register copy | 60.574 ms | −10.61% | −10.83% to −10.38% |
| K0 K tail, wide full blocks plus scalar tail vs hipBLASLt `16093` | 1.144 ms | +45.74% | +43.76% to +46.85% |
| Grouped K1, standard packed O2/LTO off vs hipBLASLt `13430` | 155.84 µs | −0.10% | −3.42% to +5.79% |
| Grouped K1, skewed packed O2/LTO off vs hipBLASLt `13430` | 164.32 µs | +23.23% | +21.62% to +24.58% |

Alternating publish was the fastest shortlisted LLVM arm on the 4096³
K0 run. hipBLASLt's selected solution used a 32×32 tile. The
identical-image control for that group ranged from −0.31% to +0.37%.
Use the MI210 values for comparisons within this run. Clocks were
sampled after the campaign and may differ from clocks during timing.

### Grouped K1 at the same launch position

The six arms rotate one position per round. For each complete
six-round rotation, pair each arm with its reference at the same
launch position. This gives 96 pairs per comparison from the first
96 rounds. The table reports the median and middle half of
`100 × (candidate time / reference time − 1)`. Positive values
mean the candidate took longer.

| Fixture and route | O2/LTO off vs hipBLASLt `13430` | Identical-image repeat vs O2/LTO off |
| --- | ---: | ---: |
| Standard packed | +0.36% (−3.77% to +5.14%) | +6.23% (+1.10% to +11.18%) |
| Standard external | +0.87% (−3.01% to +3.95%) | +19.05% (+14.92% to +24.68%) |
| Skewed packed | +23.49% (+22.17% to +24.58%) | +5.32% (+4.62% to +6.30%) |
| Skewed external | +34.59% (+33.46% to +36.12%) | −0.36% (−0.82% to +0.27%) |

hipBLASLt retained its lead on both skewed routes. Both standard
comparisons with hipBLASLt span zero across the middle half of
the results. The persistent gap between identical images on
standard external shows that launch position alone cannot explain
the variation. The rotation also keeps the arms in the same cyclic
order, so the previous arm can still differ between matched samples.
These standard runs leave the effect of LLVM optimization level and
link-time optimization unresolved.
[Position-matched comparisons](k1-position-matched.tsv)

## Image reproduction and remaining runs

All 59 images across gfx90a, gfx950 and gfx1250 reproduced the
published assembly, object and linked code-object hashes. The source
was `19bb571c39f62fe100eac5e97d99ffc2fac284fc`. The local image
used ROCm 10.2, the pinned AMD LLVM 22 backend
(`f58b06dce1f9c15707c5f808fd002e18c2accf7e`), and Ubuntu Clang
20.1.2 as the generator host compiler. An initial GCC 13 build
produced different hashes and did not enter the GPU campaign.
[Published shortlist proof](../k0-k1-cpu-campaign-20261218/GPU-VERIFICATION.tsv)

- **gfx950** · Submitted all ten K0 and four K1 images as Alola jobs
  `68909281` (MI350X) and `68909301` (MI355X), with a separate
  4096³ comparison against explicit hipBLASLt algorithm `63943`.
  Slurm last showed the MI355X job running and the MI350X job waiting
  for resources. Receipt collection is pending recovery of the Alola
  SSH connection.
- **gfx1250** · The 21 exact-hash images are staged locally. The Alola
  inventory showed no matching accelerator.
- **gfx1100** · W7800 correctness job `68902163` and dependent timing
  job `68902273` remain the path for physical results.
