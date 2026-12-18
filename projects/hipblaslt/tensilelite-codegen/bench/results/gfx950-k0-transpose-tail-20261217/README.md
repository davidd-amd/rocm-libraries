# gfx950 K0 combines transposing B reads with separate K-tail staging

On MI355X, combining the two changes brought the 1024×1024×1025
K-tail workload to **17.98 µs**. The combined kernel took 18.75%
less GPU time than separate-tail staging alone, 45.53% less than
transposing B reads alone, and 10.54% less than hipBLASLt's 32×32
heuristic solution (`62155`, 20.18 µs). The middle half of the
paired change against hipBLASLt was −11.22% to −10.35%. The
duplicate LLVM control ranged from −0.28% to +0.47%.

On 4096³, the combined kernel took 544.50 µs, 0.91% more than
transposing B reads alone by paired median. hipBLASLt's explicit
256×256 solution (`63943`) took 106.46 µs. On the aligned and
N-edge workloads, combining the changes added 2.26% and 0.91%
relative to transposing B reads alone.

Alola job `68902768` reused five code objects from the
[LDS comparison](../gfx950-k0-lds-hardware-20261217/README.md).
The source and runner revision was
`43a5d5da2f1ec5004dd9f456f6262c3cafc4966e`. Each image passed
all 15 CPU GEMM, hipBLASLt, and padding checks in both runs.
The benchmark used 31 paired rounds after ten warmups, with
32 launches per K-tail sample and two per large sample.
[Paired timings](comparison.tsv) · [Image manifest](manifest.json)

The K-tail profiling passes repeated exact output verification.
The combined image issued 624,640 LDS instructions, versus
1,148,928 for transpose alone and 1,435,648 for separate-tail
staging alone. Both transposing images recorded 540,672 LDS
bank-conflict cycles.
[Hardware counters](counters.tsv) · [Dispatch metadata](dispatches.tsv)
