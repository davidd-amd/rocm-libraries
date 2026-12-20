# MI210 alternates operand registers across prefetch refills

The opt-in issued **2.1–2.8% fewer wave instructions at K128** and **4.9–5.6% fewer at K256** than fragment PHI in matched CPU replay. Code grows by 2,880–3,392 bytes and some builds use up to twelve more vector registers. Actual GPU timing is pending.

## Where the remaining copies came from

At K128 the largest excess opcode versus the pinned writer is `s_and_b64`, with 39,936–40,960 additional mask operations. At K256, the largest is `v_mov_b32` with LTO off and `v_add_u32` with LTO on. The [native comparison trace](gfx90a-k1-fragment-phi-native-gaps.tsv) lists all cases and the location of the most regular repeated data movement.

On the fragment PHI baseline, LLVM emits 18 consecutive general vector register copies after the LDS publish. The copies move the already-prefetched A and B values into the register assignments the next iteration expects. This accounts for 18,432 register-copy instructions at K128 and 55,296 at K256 in each matched launch. In 128×16 LTO off, the first copies at offsets 0x1834–0x1878 follow the final `ds_write_b64`:

```asm
v_mov_b32_e32 v57, v77
v_mov_b32_e32 v56, v76
v_mov_b32_e32 v55, v75
```

Both named MI210 requests set the existing `alternate_operand_registers` field. The shared emitter uses its existing LLVM block-cloning helper to give alternating turns different carried operands. This adds a second machine-code loop body without adding generator code for loading, LDS publication, or MFMA. The 32-bit offset guard and its original wide-address fallback continue to select legal loads.

## Matched CPU counts and resources

Both launch routes show the same reduction for each row. General vector moves fall by 13,312–16,384 at K128 and 45,056–51,200 at K256. The AGPR moves, MFMA, LDS, global reads and barriers agree between both arms. Wait issues increase by 1,024–4,096 at K128 and decrease by 4,096–8,192 at K256. The [instruction table](gfx90a-k1-rotate-queue-wave-issues.tsv) includes both routes and the pinned writer.

| Tile | Device LTO | K128 issues saved | K256 issues saved | Text bytes before → after | Note VGPRs before → after | Note SGPRs before → after |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 128×16 | Off | 24,576 | 74,752 | 16,384 → 19,584 | 124 → 124 | 83 → 87 |
| 128×16 | On | 30,720 | 67,584 | 16,576 → 19,968 | 124 → 136 | 81 → 87 |
| 16×128 | Off | 22,528 | 73,728 | 16,000 → 18,880 | 124 → 128 | 81 → 85 |
| 16×128 | On | 30,720 | 68,608 | 16,384 → 19,776 | 128 → 136 | 79 → 85 |

The 128×16 descriptor reports next-free VGPR 129 with LTO off and 136 with LTO on. The 16×128 descriptor reports 169 in both builds. LDS is 20,992 bytes or 22,784 bytes, depending on shape, and scratch is zero.

The compact ABI, packed and external records, and expected output passed both LTO builds. Tests compare the original kernel on aligned K128/K256, positive and negative beta, beta zero with null C, odd strides, incomplete panels, an unlaunched record, and high addresses. Address traces above 4 GiB confirmed the full-address fallback. Removing each of the eight static barriers in any candidate image failed the LDS ordering check. All existing assembly controls, including the four fragment-PHI images, matched byte for byte.

The variant is an explicit opt-in. Use the [four-arm MI210 run](gfx90a-k1-single-bank-lds-device.md#compare-prefetch-register-rotation) to measure how the lower issue counts and higher code and register cost affect elapsed time.
