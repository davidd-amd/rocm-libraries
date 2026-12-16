# Sparse liveness with the stock LLVM headers

Two LLVM source-only patches preserve the existing header and class
layout. The first scopes a register-write tracker to the analysis thread.
The second tracks the physical registers and subregisters named in each
block and keeps the dense path for blocks with call-clobber masks.

| gfx90a request | Device LTO | Scoped tracker with BOLT | Block tracker with BOLT |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | On | 2.90 ms | 3.56 ms |
| K1 | On | 3.77 ms | 3.00 ms |
| K0 prefetch 2 | Off | 4.29 ms | 1.46 ms |
| K1 | Off | 5.43 ms | 6.50 ms |

These are median paired CPU generation savings versus the recompiled
stock control over 32 rounds. Each BOLT profile was trained with device
LTO off and applied to both builds. Without BOLT, the scoped tracker
saved 1.71–5.67 ms and the block tracker saved 2.30–8.45 ms over 36
rounds. These measurements cover the tested host and requests.

All 64 gfx90a comparisons matched stock assembly, ELF and linked code
objects and passed repeat generation. Both patches also produced
identical machine IR immediately after liveness analysis for calls
with real clobber masks and for loops without masks on gfx90a, gfx942,
gfx950 and x86-64. The verifier ran before and after the pass.

[Scoped tracker patch](tls.patch) · [Block tracker patch](direct.patch) ·
[BOLT timings](clean-fresh-bolt-time.tsv) · [Machine IR checks](abi-mir.tsv)
