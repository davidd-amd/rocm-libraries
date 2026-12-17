# Wait planner follow-up on gfx90a

Preallocating each block's instruction storage and skipping VMEM depth
scans when no pending register can match each saved about 0.1 ms in
the planner. Storing pending definitions as sorted register lists
made K1's planner **0.67–0.92 ms slower**. The dense masks remain
in the adapter for pending definitions.

| Probe | Paired planner savings across four cases |
| --- | ---: |
| Reserve block instruction storage | 0.09 to 0.15 ms |
| Skip searches using a conservative union of pending definitions | 0.06 to 0.19 ms |
| Cache memory opcode classification by opcode ID | 0.01 to 0.08 ms |
| Append VMEM producers at the end of the depth vector | −0.08 to 0.01 ms |
| Build audit JSON only when requested | −0.16 to 0.02 ms |
| Cache physical register units for both counters | −0.12 to −0.01 ms |
| Represent pending definitions as sorted sparse register lists | −0.92 to −0.15 ms |
| Build the wait adapter at host optimization level O2 | −0.17 to 0.01 ms |
| Build the wait adapter at host optimization level O3 | −0.06 to 0.05 ms |

Positive numbers mean lower CPU time. These are paired medians against
the compact adapter without BOLT, for K0 prefetch 2 and K1 with device
LTO on and off. Results for the full generation command were mixed.
The phase measurement covers planning. Audit JSON is created after
planning, so its phase differences reflect measurement variation and
possible host code layout effects. The O2 and O3 variants retain
assertions and apply the flag only when compiling the adapter source.

All 96 parity comparisons passed. The matrix includes K0 prefetch 0,
1 and 2 and K1 in both LTO builds. It checks full assembly, assembled
ELF, linked HSACO, and repeated generation against independent stock
LLVM. Each patch applies independently after the
[combined wait-planner probe](../gfx90a-wait-planning-20261216/both-probe.patch).

[Storage and host compiler flags](transfer-summary.tsv) ·
[VMEM scan](visible-summary.tsv) · [Instruction decoding](decode-summary.tsv)
