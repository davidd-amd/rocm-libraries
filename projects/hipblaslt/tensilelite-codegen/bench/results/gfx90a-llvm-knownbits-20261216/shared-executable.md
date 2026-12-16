# Known bits in one executable per LTO setting

A follow-up put the eager and lazy versions of the operator analysis in
the same executable, with a separate switch for the context guard.
Without BOLT, the early context guard and narrower temporary scope
both showed mixed optimizer and total CPU timings. The larger gains in
the separately linked BOLT experiment therefore need a controlled BOLT
comparison before they can be attributed to fewer optimizer operations.

Times cover 16 paired rounds for each of K0 prefetch 2 and K1, with a
separate 16-round measurement around IR optimization. All 32 parity
checks matched stock assembly, ELF and linked code objects and
repeated exactly.

[CPU timings](shared-executable-time.tsv) · [Parity](shared-executable-parity.tsv)
