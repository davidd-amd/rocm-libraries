# CPU work in the gfx90a wait planner

The probe replaces each instruction's dense touched-register mask with
a small vector of register units. A separate change indexes block
state by machine block number. Combining both changes saved
**0.60–2.17 ms** in wait planning across K0 prefetch 2 and K1 with
device LTO on and off. In these runs, median paired generation savings
ranged from 0.85 to 5.96 ms.

The phase comparison used 20 paired rounds, and the generation
comparison used 24 paired rounds. These were non-BOLT builds.
All 32 comparisons matched the stock LLVM assembly, ELF and linked
code objects, and repeated exactly. Both the sparse and combined
variants passed the native wait, launch ABI and negative fixture
checks in both LTO builds.

[Raw timings](clean-no-bolt-time.tsv) · [Paired medians](paired-medians.txt) ·
[Stock parity](clean-no-bolt-verify.tsv) · [Combined probe](both-probe.patch)
