# gfx1250 K0 transposing global B loads

**K0 can use K1's direct B load builder.** The aligned prefetch-1 case
runs 16% fewer wave instructions in rocJitsu. The four K0 waves
issue their own B reads, adding 19% to global memory instruction count.
Both versions match CPU GEMM. Physical GPU timing is pending.

| Aligned 64×128×224, prefetch 1 | Wide through LDS | Wide with direct B |
| --- | ---: | ---: |
| Wave instructions | 42,560 | 35,712 |
| Global memory instructions | 1,152 | 1,376 |
| LDS instructions | 3,808 | 0 |
| Workgroup barrier waits | 448 | 0 |
| Global load waits | 512 | 480 |
| WMMA instructions | 224 | 224 |
| VGPRs per thread | 88 | 70 |
| LDS per workgroup | 2,048 B | 0 B |

Both profiles use the same 128-thread workgroup, ROCm LLVM 22 backend
O2 and device LTO off. The direct path has no LDS publication because
each wave reads B into its own WMMA operands. At prefetch 1, the
aligned loop consumes two tiles after waits of four and zero. At
prefetch 2, it consumes three tiles after waits of eight, four and
zero. Prefetch 2 uses 94 VGPRs, up from 88 in the LDS control.
The 129-column workload uses an odd B stride and takes the
bounds-checked fallback in both profiles.

The [96 recorded rocJitsu dispatches](rocjitsu-profiles.tsv) cover
prefetch 0, 1 and 2, backends O1 and O2, both device LTO settings,
and aligned, K-tail, misaligned and N-edge inputs. All 24 images
assemble and link, preserve the captured 176-byte argument layout and
reproduce their generated artifacts. All 12 direct B images pass
pointer-array batches, both split-K workspace routes, the captured
conversion kernel and direct output with mixed epilogues. Moving a
transposing load by 16 bytes makes the first aligned output -28
instead of 27, and the CPU comparison rejects it.

All 12 direct images also pass 660 prefetch cases each. Three
additional O2 images with LTO off cover 34,992 seeded fractional GEMM
and padding checks above 4 GiB and 2,340 partial mapping dispatches.

Fifteen control images reproduce their assembly, assembled objects
and code objects byte for byte with this option enabled. The controls
cover gfx1250 K1, gfx950 K0 and K1 and the 16×16 control, gfx942 K0,
gfx90a K0 and K1, and gfx1100 K0.

[Build and verify the K0 comparison](../../README.md#compare-gfx1250-k0-transposing-global-loads)
