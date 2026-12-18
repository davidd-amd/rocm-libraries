# Sparse liveness with the stock LLVM headers

Two LLVM source-only patches preserve the existing header and class
layout. The first scopes a register-write tracker to the analysis thread.
The second tracks the physical registers and subregisters named in each
block and keeps the dense path for blocks with call-clobber masks.

These are median paired CPU generation savings versus the recompiled
stock control over 32 rounds. Each BOLT profile was trained with device
LTO off and applied to both builds. Without BOLT, both the scoped tracker and the block tracker reduced CPU time over 36 rounds. These measurements cover the tested host and requests.

All 64 gfx90a comparisons matched stock assembly, ELF and linked code
objects and passed repeat generation. Both patches also produced
identical machine IR immediately after liveness analysis for calls
with real clobber masks and for loops without masks on gfx90a, gfx942,
gfx950 and x86-64. The verifier ran before and after the pass.

[Scoped tracker patch](tls.patch) · [Block tracker patch](direct.patch)
[Machine IR checks](abi-mir.tsv)
