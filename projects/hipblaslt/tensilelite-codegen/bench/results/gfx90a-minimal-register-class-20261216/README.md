# Filtering physical register classes before type checks

Checking register membership first avoided **99.89%** of LLVM's
type legality checks at this call site in K0 and K1 on gfx90a.
The full BOLT executable still took 0.29–0.50 ms longer with
device LTO on. The LTO-off intervals included zero. Both changes
remain experiments.

The pinned LLVM implementation tests each class's value-type
legality, register membership, and subclass relationship when choosing
the smallest usable physical register class. The membership probe
checks membership first. The eligibility probe also tests the subclass
relationship before checking value types. Both preserve iteration order
and class selection.

The direct check made 2,304 queries per variant on gfx90a, gfx942,
gfx950, and x86-64. It compared the returned class IDs and null
results for a deterministic subset of physical registers and nine
machine value types. The membership probe saved 2.30–2.41 ms per
2,304-query sweep on the three AMDGPU targets before BOLT. The full
kernel generator makes 171–203 calls per measured case.

The plain comparison had 44 paired full-command timing rounds per
case for all three variants. Fresh BOLT compared the stock and
membership versions with 48 rounds per case. The plain and BOLT
builds passed 24 and 16 full comparisons, respectively, with stock
LLVM across K0 prefetch 0, 1 and 2 and K1 with device LTO on and off.
Eighteen further supported gfx942, gfx950 and gfx1100 comparisons
matched assembly and ELF, including the 16×16 gfx950 control.

Build an independent object from the pinned ROCm LLVM
`TargetRegisterInfo.cpp` at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.
Apply each patch separately. Link the object before the pinned LLVM
archives. The counting patch records work and is separate from the
timing variants.

[Operation counts](counts.tsv) · [BOLT generation](fresh-bolt-summary.tsv) ·
[Plain generation](no-bolt-summary.tsv) · [Direct timing](direct-summary.tsv) ·
[Direct parity](direct-parity.tsv) · [Cross-target parity](cross-target.tsv)
