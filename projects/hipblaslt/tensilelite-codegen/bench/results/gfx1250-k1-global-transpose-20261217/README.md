# gfx1250 K1 direct transposing B loads

**The wide-transpose option removes K1's 1 KiB LDS allocation.**
It preserves the grouped launch arguments and uses the same wave32 WMMA
and prefetch builders as K0. In the aligned rocJitsu fixture, both grouped
routes execute about 14% fewer wave instructions and produce the same
output as CPU GEMM. Physical GPU timing is pending.

| Packed K1, five aligned workgroups | Wide, prefetch 1 | Transpose, prefetch 1 | Wide, prefetch 2 | Transpose, prefetch 2 |
| --- | ---: | ---: | ---: | ---: |
| Wave instructions | 6,782 | 5,800 | 6,757 | 5,795 |
| Global memory instructions | 223 | 223 | 223 | 223 |
| LDS instructions | 594 | 0 | 594 | 0 |
| WMMA instructions | 33 | 33 | 33 | 33 |
| Global load waits | 79 | 73 | 91 | 73 |
| Vector registers per thread | 84 | 68 | 83 | 92 |

These are ROCm LLVM 22 O2 builds with device LTO off. Each K1 workgroup
is one wave. The existing builder loads B as contiguous rows, writes
those rows into LDS, and reads back the K values for each lane's output
column. The new path supplies an eight-column by eight-K block of addresses
to the LLVM global transpose intrinsic. It returns the K values in WMMA's
lane order, so the same builder can feed the result to WMMA directly.
Two transposing loads supply the 16 B values needed by each lane for each
complete WMMA block. Full tiles with aligned B addresses and strides take
that path. Strided or partial tiles keep the bounds-checked scalar loads.
[LLVM gfx1250 lowering test](https://github.com/llvm/llvm-project/blob/main/llvm/test/CodeGen/AMDGPU/llvm.amdgcn.load.tr.gfx1250.w32.ll)

| External K1 route | Wide, prefetch 1 | Transpose, prefetch 1 | Wide, prefetch 2 | Transpose, prefetch 2 |
| --- | ---: | ---: | ---: | ---: |
| Wave instructions, aligned | 6,817 | 5,835 | 6,792 | 5,830 |
| Wave instructions, nine-record holdout | 281,023 | 277,941 | 285,622 | 285,526 |

In the holdout, only 16 transposing loads execute across 116 workgroups.
Prefetch 1 is the first candidate for hardware comparison because it also
reduces register use. Prefetch 2 trades higher register use for software
pipelining. Both remain explicit options.

## Verification

- All eight transpose images assemble and link for gfx1250 and preserve
  the 144-byte K1 argument layout and 32-thread workgroup. The matrix
  crosses prefetch 1 and 2, backends O1 and O2, and device LTO on and off.
  Each image reproduces its assembly, object and linked image.
- Both packed and external routes match CPU GEMM and preserve output
  padding. Across the eight transpose images, 70,784 grid dispatches
  cover all K lengths from 0 through 223, prefetch entry and drain,
  ordinary and late mapping boundaries, and groups up to 129 records.
  Both routes also pass the separate mixed-epilogue and corruption
  checks. The assembly check traces each group's transposed B
  registers to its WMMA instruction. The prefetch-1 entry waits for the
  first tile with four younger loads still in flight. Prefetch 2
  steps through waits at eight, four and zero.
- Shifting the first transposing load by 16 bytes makes the first
  output -28 instead of 27. Both grouped routes reject the changed image.
- The static wait checker reports relative register reads in the
  epilogue. Each reported producer register sits outside the eight
  registers that the loop can read. The bounded epilogue and generated
  waits were checked in the disassembly.
- The 48 earlier gfx1250 K1 configurations reproduce their original
  assembly, objects and code objects. Thirteen cross-target controls,
  including gfx90a K0 and K1 and gfx1100 K0, also reproduce exactly.

[Raw rocJitsu counts](rocjitsu-profiles.tsv) · [Build and verify both options](../../README.md#compare-gfx1250-k1-transposing-global-loads)

## Final prefetch and cross-target checks

The published generator reproduced all 16 verified 16×16 K1
prefetch images. Assembly, relocatable objects and linked code objects
matched byte for byte across direct and LDS transposing B, O1/O2,
PGR1/PGR2 and device LTO on/off.

The full CPU suite passed all 112 tests with LTO on and all 112 with
LTO off. The existing gfx90a K0 and K1, gfx1100 K0 and other cross-target
reference builds retained their assembly and linked code-object bytes.
The gfx90a and gfx1100 HIP launch paths also passed CPU GEMM in rocJitsu.
