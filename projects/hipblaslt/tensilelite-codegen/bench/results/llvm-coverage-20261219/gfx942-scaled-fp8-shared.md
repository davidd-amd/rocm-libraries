# gfx942 scalar-scaled FP16 and FP8 FNUZ

Both operand placements now use the shared LLVM kernel builders with the original 192-byte version-3 packet. Both device LTO modes match all 35 linked argument records. Each of the four generated images matches its original writer and independent CPU calculation across nine launches, 8,640 FP16 outputs and 2,208 guards.

The packet declares one nullable FP32 pointer at byte 104 for A scale and one at byte 112 for B scale. The output builder reads each scalar with a default value of 1, multiplies `(alpha * scaleA) * scaleB` in FP32 and uses that value for the accumulation before row scale and beta C. The byte-wide operand loads, conversion to FP16, LDS staging, traversal and MFMA are shared with the unscaled path. Its 136-byte packet and existing assembly stay byte-identical.

| Case | Check |
| --- | --- |
| Null scales | Both, either, and neither pointer present across aligned and two-batch M/N/K-edge matrices |
| Active beta | FP16 C contributes in every case, with guard checks on D |
| Scale order | A dot product of 1 and C = 0 put the ordered FP32 result on a half-precision midpoint. Original and LLVM write FP16 1.0. Reversed order or combining both scales first gives 1.0009765625. |
| Assembly and object | Each side and LTO mode repeats exactly across assembly, object and linked executable |
| Existing configurations | 72 assembly comparisons match their previous bytes, including all four unscaled side/LTO pairs |

The order fixture uses alpha, A scale and B scale bit patterns `0x3fa014c1`, `0x3f86625e` and `0x3f431121`. The numerical replays use ordinary strided GSU 1, null row scale and bias, and disabled activation. The packet retains the original optional output fields. Catalog admission, split-K, and GPU runtime measurements remain separate.

## Reproduce

Build the ordinary LLVM generator twice, with device LTO ON and OFF, using the ROCm 7.2.4 LLVM 22 toolchain and LDS pilot from the [unscaled proof](gfx942-unscaled-fp8-shared.md). The [scaled receipt](gfx942-scaled-fp8-shared.tsv) pins each Equality YAML, solution 27, its original writer version, and both linked image hashes.

```sh
generator-llvm-ordinary --emit-config k0-32x16-mfma16-fp8-a-scaled --target gfx942 --output kernel.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj kernel.s -o kernel.o
ld.lld -shared kernel.o -o kernel.hsaco
llvm-readobj --notes kernel.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE kernel.hsaco SYMBOL --gfx942-scaled-fp8 a
```

Use `fp8-b-scaled` and replay argument `b` for FP8 on B. Use the appropriate exported symbol for each original and LLVM executable. Compare both notes and replay logs. The gfx90a/gfx942 focused CTest command exercises the 136- and 192-byte variants for exact metadata and wrong-target rejection.
