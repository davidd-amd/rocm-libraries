# Stock LLVM and the wait adapters on gfx90a

The baseline here is the standalone generator with LLVM's own wait
insertion pass. The previous adapter, compact adapter and final
adapter use the same generation sources, target inputs, toolchain
and release build flags. The benchmark changes only the wait pass
or its adapter implementation.

The three-way comparison used the previous adapter from
`2fe00cb0a62` and the compact adapter from `8a904597a8f`. It
timed K0 prefetch 2 and K1 with 48 full-command pairs per case.
The final check used the adapter from `9cb60657aa8`, with 36 pairs
for each of K0 prefetch 0, 1 and 2 and K1. Both comparisons cover
device LTO on and off and run with and without host BOLT.

Each BOLT profile was trained independently on K0 prefetch 1 and K1
with device LTO off, then applied to its two host executables. Stock
LLVM was linked with relocation records so it could receive the same
BOLT treatment. Every sample ran a fresh process and checked the
entire emitted assembly against independent stock LLVM.

## Final comparison

The final adapter saved **0.75–3.64 ms of CPU generation time**
in the paired BOLT medians. All eight medians favored the adapter.
Seven bootstrap intervals were above zero. The K0 prefetch 1
interval with device LTO off included zero.

| gfx90a request | Device LTO | Saving with BOLT | Saving without BOLT |
| --- | --- | ---: | ---: |
| K0 prefetch 0 | On | 1.88 ms | 1.52 ms |
| K0 prefetch 0 | Off | 1.11 ms | 4.59 ms |
| K0 prefetch 1 | On | 3.07 ms | 1.81 ms |
| K0 prefetch 1 | Off | 0.75 ms | 3.02 ms |
| K0 prefetch 2 | On | 3.63 ms | 1.87 ms |
| K0 prefetch 2 | Off | 3.10 ms | 3.73 ms |
| K1 | On | 2.74 ms | 2.50 ms |
| K1 | Off | 2.28 ms | 4.31 ms |

The plain builds saved 1.52–4.59 ms by paired median. The plain K0
prefetch 0 interval with device LTO on included zero.

Each BOLT mode passed 24 three-way and 16 final comparisons.
The checks compare full assembly, assembled ELF, linked HSACO
and repeated generation to stock LLVM. The final host BOLT build
also matched assembly and ELF for nine supported gfx942, gfx950
and gfx1100 requests using the pass-through route. That matrix
includes the 16×16 gfx950 control.

[Final BOLT estimate](final-fresh-bolt-summary.tsv) ·
[Final plain estimate](final-no-bolt-summary.tsv) ·
[Three-way BOLT estimate](three-way-fresh-bolt-summary.tsv) ·
[Final BOLT parity](final-fresh-bolt-verify.tsv) ·
[Cross-target parity](final-cross-target.tsv)
