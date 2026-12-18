# CPU work in the gfx90a wait planner

The adapter now stores each instruction's touched register units in
an LLVM small vector and indexes block state by LLVM machine block
number. Together these changes reduced CPU time in the wait planner and across the full generation command in the fresh BOLT comparison.

Savings are medians of paired CPU-time differences against the previous
wait adapter. Each variant had its own fresh BOLT 19.1.1 profile trained
on K0 and K1. The comparison used 24 planner and 48 full-command pairs
per request and LTO configuration on a Ryzen AI 7 PRO 350. All eight
bootstrap intervals for the combined candidate were above zero. Before
BOLT, the earlier experiment also found planner savings.

A second run compared the previous and compact BOLT adapters with
72 full-command and 36 planner timing pairs per configuration.
It confirmed lower planner and full-command CPU times. All eight paired bootstrap intervals were
above zero. Use this second run as the more conservative estimate.
[Confirmation summary](confirmation-bolt-summary.tsv)

The four BOLT variants and both device-LTO builds passed all 32
comparisons with independent stock LLVM for K0 prefetch 0, 1 and 2 and
K1. Full assembly, assembled ELF and linked HSACO matched byte for
byte, and repeated generation matched. The normal CMake
`gfx90a-host-bolt` target passed the same matrix with the shipped
source and checked the original launch ABI, machine wait decisions,
and the fixtures for unsupported instructions. All 24 LLVM CTests
passed across the two device-LTO builds before an include-only cleanup.
The CMake BOLT workflow rebuilt the final source.

The BOLT binaries also matched stock LLVM's assembly and ELF for the
supported gfx942, gfx950 and gfx1100 requests with the adapter in
pass-through mode. Both generators rejected the same unsupported
requests. The older partial VMEM and LGKM modes produced the same
assembly and audit traces as the previous adapter.

[BOLT paired summary](fresh-bolt-summary.tsv)
[Stock parity](clean-fresh-bolt-verify.tsv)
[Cross-target parity](cross-target-bolt-parity.tsv) · [Partial waits](legacy-wait-parity.tsv)
