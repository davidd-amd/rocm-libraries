# MI210 grouped GEMM with bounded 32-bit panel offsets

The opt-in kernel issues **14–18% fewer wave instructions** than the paired 128-bit LDS kernel in bounds-checked CPU replay of the aligned K256 launch. GPU event timing is pending. The output is unchanged, the generated code is about 2.2 KiB larger, and the existing configurations still generate the same assembly.

## What changed

The opt-ins cover the two single-split compact HHS configurations at DepthU64 and prefetch 2. Previously, each lane formed a full 64-bit address for each 64-bit A or B read. The trial checks whether each complete matrix view fits in an unsigned 32-bit byte offset, the tile is full, K is a multiple of 64 and both operand pointers and strides give 8-byte alignment. The kernel then keeps each uniform 64-bit matrix base in scalar registers and supplies a 32-bit lane offset.

```asm
; Original full-address load
global_load_dwordx2 v[12:13], v[10:11], off

; Uniform scalar base and a per-lane offset
global_load_dwordx2 v[16:17], v6, s[40:41]
```

One branch before the first load selects which address form to use. Overrange, misaligned or incomplete matrices use the original queue and its vector/scalar checks. Both queues come from one reduction emitter. They use the same LDS layout, MFMA steps and result writer. The bounded span test and scalar-base builder are shared with the gfx950 Stream-K path.

## CPU evidence

rocJitsu counted these issued wave instructions for a K256 launch with 256 workgroups. The MI210 runner measures elapsed time. The source controls are compact HHS native row 123 (128×16) and row 170 (16×128). Both use the pinned source commit and launch packet in the [MI210 device instructions](gfx90a-k1-single-bank-lds-device.md).

| Tile | Device LTO | Native packed / external | Paired 128 packed / external | Offset32 packed / external | Issue reduction |
| --- | --- | ---: | ---: | ---: | ---: |
| 128×16 | Off | 980,224 / 984,320 | 1,949,184 / 1,955,328 | 1,596,928 / 1,603,072 | 18.1% / 18.0% |
| 128×16 | On | 980,224 / 984,320 | 2,029,056 / 2,033,152 | 1,712,640 / 1,716,736 | 15.6% / 15.6% |
| 16×128 | Off | 1,007,872 / 1,011,968 | 1,876,480 / 1,882,624 | 1,582,592 / 1,588,736 | 15.7% / 15.6% |
| 16×128 | On | 1,007,872 / 1,011,968 | 1,967,616 / 1,971,712 | 1,692,160 / 1,696,256 | 14.0% / 14.0% |

- Both shapes execute 184,320 fewer carry-producing vector additions. The paired baseline uses at least 73,728 of those additions directly to form the 36,864 vector panel load addresses. Trace attribution counts only direct producers within the same basic block.
- Both paired implementations issue 36,864 vector panel loads, 36,864 LDS writes, 24,576 128-bit LDS reads, 32,768 MFMA steps and 8,192 barriers. The native images also match the LDS and MFMA counts. LLVM's generated wait issue count changes. Table totals include the resulting control-flow and wait differences.
- The remaining output loop issues 294,912 wave instructions with LTO off and 382,976 with it on. Dynamic accumulator extraction, the per-element beta/C path and C/D address/bounds checks account for this loop in the shared output emitter. It retains 49,152–53,248 carry instructions. Both generated layouts also make 65,536 VGPR-to-AGPR or AGPR-to-VGPR transitions in their MFMA loops.
- The linked .text grows from 13,888–14,336 bytes to 16,128–16,640 bytes. Reported VGPRs stay at 132 except 16×128 with LTO on, which increases to 136. The wide tile's descriptor retains `.amdhsa_next_free_vgpr 169`. Both LLVM arms reserve 20,992 / 22,784 bytes of LDS by tile and use zero scratch.

The local replay compared 132 image and fixture combinations with native, including both argument routes. It checked normal buffers, odd or shifted input views, output guards and padding, one unlaunched record, short tails, K128 and K256. An additional 60 native and LLVM route checks use high virtual addresses and a single workgroup. At K64 in range the trial issues 36 bounded vector loads per workgroup. When the effective span of either matrix is over 4 GiB, no narrow load issues and the relevant panel uses the original full-address loads. These targeted cases validate the reached first tile with normal-size allocations.

All four trials assemble and link deterministically. They preserve the native 104-byte packet, 88-byte packed record, 196-byte external record and metadata layout. Eight existing gfx950 Stream-K controls and 76 existing named gfx90a/CDNA assemblies remained byte-exact in the pinned builds. All four barrier-deletion checks in each generated image fail the LDS ordering check.

The [instruction attribution table](gfx90a-k1-paired-offset32-wave-issues.tsv) records both launch routes by shape, build and arm. For actual MI210 timing, `PAIRED_OFFSET32=1` selects native, default two-bank, paired128 and offset32 in a shared four-arm run. The run verifies every image before measuring and publishes only after the final correctness check.
