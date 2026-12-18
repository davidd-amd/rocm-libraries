# Where the wait planner spends CPU time

For K1, propagating VMEM state took more time than propagating LGKM state. For K0 prefetch 2, VMEM propagation took less time than LGKM propagation. Each measured assembly matched the corresponding independent stock
LLVM output.

Two follow-up probes changed LGKM queue propagation.

- **Revisit changed successors.** Use the same block order and
  make a block eligible when a predecessor's queue changes, as
  the VMEM dataflow already does. Planner medians were lower. The full command showed mixed results.
- **Check before copying.** Compare a predecessor's queue before
  copying it into the merge. Planner medians showed mixed results.

These probes remain experiments. For each timed request and LTO
configuration, the comparison used 30 paired planner measurements
and 40 paired measurements of the full command on a Ryzen AI 7 PRO
350 with ROCm LLVM 22.0.0git. The timing intervals in the summary
bootstrap the median of the paired differences. Positive differences
mean the candidate used less CPU time. CPU contention widened
whole-command intervals, all of which include zero.

All 24 verified cases matched the full assembly, assembled ELF
and linked HSACO from stock LLVM, and repeated exactly. The cases
cover K0 prefetch 0, 1 and 2 and K1, device LTO on and off, and all
three versions. Apply each probe independently after the
[combined wait-planner probe](../gfx90a-wait-planning-20261216/both-probe.patch).
[Paired summary](summary.tsv)
[Parity checks](clean-no-bolt-verify.tsv)
