# Register alias and superclass lookup candidates

Four variants return the same register-query results as the pinned ROCm
LLVM build (`f58b06dce1f9c15707c5f808fd002e18c2accf7e`). Each AMDGPU
target covered 21,258 physical registers and 109,175 class and
subregister-index candidates. The x86-64 control covered 391 physical
registers and 388 candidates. The driver samples 18,000 superclass
queries from those candidates for each target and variant.

| Variant | Change |
| --- | --- |
| Local alias mask | Mark alias register IDs in a local bit vector and copy the set bits in order. |
| Thread-local alias mask | Reuse the same bit-vector storage across queries on one thread. |
| Cached superclass composition | Compute each right-hand subregister composition once per query and skip nonmatching class-mask intersections. |
| Combined | Apply the local alias mask and cached superclass composition together. |

For each target and variant, the existing [MIR query driver](../gfx90a-llvm-register-queries-20261216/register-mir-check.cpp)
hashes the complete ordered alias lists and the superclass results it
enumerates. The [parity table](query-parity.tsv) includes the counts and
both hashes. The [fixture](../gfx90a-llvm-register-queries-20261216/calls.ll)
is the same for all variants. Each patch applies to the pinned LLVM
source and is linked into a separate copy of the register-query driver.

## CPU generation with BOLT

The local alias mask and superclass change together saved
**2.18–3.49 ms for full generation** and **0.20–0.90 ms in LLVM's
register coalescer**. These are paired medians against a generator
built from the stock source, on a Ryzen AI 7 PRO 350. All four
bootstrap intervals for the combined BOLT comparison were above
zero. The non-BOLT results were inconclusive for full generation.

| gfx90a request | Device LTO | Coalescer saving | Full command saving |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | On | 0.30 ms | 2.61 ms |
| K0 prefetch 2 | Off | 0.20 ms | 2.18 ms |
| K1 | On | 0.90 ms | 3.49 ms |
| K1 | Off | 0.40 ms | 2.89 ms |

The test linked each variant against the pinned ROCm SDK as a separate
host executable. Each had its own BOLT 19.1.1 profile trained on K0
and K1. The study used 48 BOLT and 40 non-BOLT full-command timing
pairs per request and configuration, plus 20 phase-timing pairs each.
All 40 artifact comparisons passed in each BOLT mode, covering K0
prefetch 0, 1 and 2 and K1 with device LTO on and off. The checks
compare full assembly, assembled ELF and linked HSACO with independent
stock LLVM, and repeat generation.

[Fully paired BOLT results](fresh-bolt-summary.tsv) ·
[Non-BOLT paired results](no-bolt-summary.tsv) ·
[Stock parity with BOLT](clean-fresh-bolt-verify.tsv) ·
[Stock parity without BOLT](clean-no-bolt-verify.tsv)

The larger repeat used 72 full-generation pairs and 28 phase pairs
per request and device-LTO setting. It confirmed **2.28–2.63 ms**
less full-command CPU time and **0.20–0.30 ms** less coalescer time
with BOLT. Both intervals for all four settings were above zero.
The two changes are available as pinned LLVM source patches.
[Confirmation summary](confirmation-bolt-summary.tsv) ·
[Confirmation samples](confirmation-bolt-timings.tsv)
