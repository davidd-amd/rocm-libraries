# Physical register dependencies in LLVM's machine scheduler

The scheduler can encounter the same instruction and operand through
several units of a physical register. In gfx90a K0 prefetch 2 and K1,
55.2–56.1% of data dependency candidates and 41.9–48.1% of output or
anti-dependency candidates repeated a pair already seen for the current
operand.

The probe tests reusing the register-unit range, skipping repeated data
dependency candidates, and skipping repeated output or anti-dependency
candidates. The modes exercise each change individually and in
combination. The first occurrence of each pair keeps the stock visit
order. All 64 requests passed the machine verifier and matched stock
assembly, object files and linked code objects, including repeat
generation. The matrix covers K0 prefetch 0, 1 and 2 and K1 with device
LTO on and off.

These are counts of work and output checks. The CPU timing test is
tracked separately.

[Operation counts](counts.tsv) · [Parity matrix](parity.tsv) ·
[LLVM probe patch](physical-dependency-probes.patch)
