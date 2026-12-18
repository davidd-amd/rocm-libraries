# gfx950 K0 wide staging with a short K tail

**Both strategies reduce the instructions executed for an aligned
GEMM with a short K tail.** Guarded staging retains the control's
register count. A separate tail uses eight more vector registers and
executes fewer instructions when every K block is full. On MI355X, guarded staging and a separate tail reduced K-tail GPU
time by 34.06% and 40.06% against the 8-byte control.
[MI355X timings and counters](../gfx950-k0-lds-hardware-20261217/README.md)

K0's existing staging guard sends a whole workgroup through scalar
loads when K has a remainder. Both candidates keep the wide loads
for full K blocks when the matrix addresses, strides and output tile
permit them. They use the same 256-thread 32×64 tile, MFMA K=32,
14,592 bytes of LDS, and eight bytes of B padding.

| Strategy | Aligned K=224 wave instructions | Short K=225 wave instructions | VGPRs per thread, LTO off / on |
| --- | ---: | ---: | ---: |
| Scalar fallback for a short K | 32,240 | 54,296 | 124 / 120 |
| Guard each queued block | 35,088 | 38,896 (−28%) | 124 / 120 |
| Run the short block after the queue drains | 33,424 | 37,940 (−30%) | 132 / 128 |

These are rocJitsu counts for 64×128 with LTO off. All three execute
the same number of MFMA instructions. The K-tail workload has 228 FP16
elements between A rows, 128 between B rows and a 225-element reduction. Its last LDS block
contains one valid K value and zeros for the other 31 slots. The
guarded strategy checks each prefetched block's range. The separate
strategy runs the same prefetch loop for full blocks and stages the
partial block only on the split that owns it.

A misaligned A stride still selects scalar staging. An N-edge case
retains wide staging for its full tiles and safely falls back on the
edge. The wider-MFMA profiles with eight bytes of B padding report
zero bank conflicts in both tail strategies. Physical GPU timings
will show whether fewer instructions offset extra control flow and
register use.

## Checks

The [rocJitsu summary](rocjitsu-profiles.tsv) records the image hashes,
four CPU GEMM workloads per profile, and the dynamic instruction and
LDS counts. The 18 linked images preserve their launch layout and are
repeatable with LTO off and on. The ten control profiles match their
previous assembly, objects and linked images byte for byte. The
static wait checker reports no diagnostics on the eight tail images.

The control and both strategies passed 23,220 rocJitsu dispatches
with LTO off and on. The fixture crosses every K from 0 through 257
with full and edge tiles, five operand alignment cases, two batches,
fractional values and device addresses above 4 GiB. The linked-IR
replay also checks both split-K workspace schedules and the direct
epilogue.

[Build and benchmark both tail variants](../../README.md#compare-gfx950-k0-k-tail-staging)
