# Shared A and B panels for gfx1250 grouped row 1

The opt-in A+B prototype cuts aligned K1024 vector-memory instructions from 896 to 640. It doubles LDS instructions from 768 to 1,536 and reserves 4 KiB instead of 2 KiB. Both modes execute 256 WMMA instructions, use 106 VGPRs and reserve zero scratch. The measured trade-off is available for a hardware comparison.

## Reused code

A and B both use the existing 128-thread strip loader. Each thread reads one contiguous eight-half segment into its panel. The same loader treats M as A's row coordinate and K as its column coordinate. For B, K is the row coordinate and N is the column coordinate. The publisher writes both panels before one workgroup barrier, then the waves read their own A fragments and transposed B fragments. One existing barrier protects the two panels before the next step reuses them.

The load group queues A before B. Publishing A first made LLVM issue a wait for A and a second wait for B. The preserved prototype publishes B first, so its wait can also cover the older A load. This changes the operand ordering in the IR and reuses LLVM's normal wait insertion.

| Aligned K1024 | B-only OFF | A+B OFF | B-only ON | A+B ON |
|---|---:|---:|---:|---:|
| Vector-memory operations | 896 | 640 | 896 | 640 |
| LDS operations | 768 | 1,536 | 768 | 1,536 |
| Workgroup barriers | 512 | 512 | 512 | 512 |
| Global-load waits | 400 | 384 | 400 | 400 |
| LDS waits | 512 | 512 | 512 | 512 |
| All wait instructions | 1,308 | 1,356 | 1,372 | 1,356 |
| Total wave instructions | 17,708 | 18,156 | 18,992–19,040 | 19,264–19,312 |

Both argument routes have the same memory and wait counts. The LTO-on wave range reflects the two argument routes. LLVM emits different `s_wait_xcnt` counts, which explains the difference in total waits. The first A-then-B trial issued 640 global-load waits per aligned launch in both modes. [Full counts](gfx1250-gridbased-grouped-cooperative-a-instructions.tsv)

## Correctness and reproduction

Both LTO modes assembled and linked repeatably and preserve the original v3 144-byte grouped launch ABI. Every case passed packed and external numerical replay against the independent CPU oracle and pinned native writer. Full-tile K352/K353, separate odd A/B strides at K1024, and the strided M/N-edge K513 case match the prior scalar fallback's WMMA/VMEM counts and execute zero LDS instructions. A two-by-two M/N tile launch at M64 N64 K512 checks nonzero tile origins. Malformed GSU2 leaves outputs and guards intact with zero WMMA, VMEM or LDS instructions.

The scalar and B-only builds preserve all 58 prior assembly outputs per LTO. The enabled build preserves the 56 unrelated outputs per LTO. Both focused K1 test runs passed all 58 fixture calls.
Use the [staging matrix device recipe](gfx1250-gridbased-grouped-device.md). It compares the four separately built variants against the same pinned writer after both LTO settings and both launch routes pass correctness.
