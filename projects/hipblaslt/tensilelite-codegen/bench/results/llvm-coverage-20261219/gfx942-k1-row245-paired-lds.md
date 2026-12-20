# gfx942 HHS row 245 paired LDS comparison

**Pairing LDS accesses removes all eight or eleven scalar spills** from the previous 64×48 DepthU64 generated kernel. Bounded address offsets remove another 6–8% of K256 CPU-replayed wave instructions. Both capture the full 144-byte v3 launch and epilogue. The catalog still rejects this row. GPU timings are pending.

| K256 packed, 256 workgroups | Pinned native | Two-bank scalar | Paired reads | Paired with bounded offsets |
| --- | ---: | ---: | ---: | ---: |
| Device LTO off | 1,139,456 | 4,025,856 | 2,113,024 | 1,938,944 |
| Device LTO on | 1,139,456 | 4,301,312 | 2,217,472 | 2,076,160 |

Pairing reduces the same-fixture issue count by 47–48%. It gives LLVM the original's 32,768 dynamic 128-bit LDS reads and 49,152 MFMA issues. The native still issues fewer global loads and uses fewer registers. The bounded case issues 28,672 loads with a uniform 64-bit base and a 32-bit lane offset at K256. The asymmetric and null-C edge fixtures take its existing 64-bit address path. [Both routes and four fixtures](gfx942-k1-row245-wave-issues.tsv)

| Image | LTO | Note SGPR / VGPR | SGPR spills | LDS bytes | Text bytes |
| --- | --- | ---: | ---: | ---: | ---: |
| Pinned native | — | 74 / 62 | 0 | 17,920 | 17,216 |
| Two-bank scalar | Off / On | 106 / 285 | 8 / 11 | 32,768 | 15,936 / 17,152 |
| One-bank scalar | Off / On | 106 / 252 | 8 / 11 | 16,384 | 15,360 / 16,576 |
| Paired reads | Off / On | 82 / 120, 84 / 120 | 0 / 0 | 16,896 | 13,312 / 13,376 |
| Paired with bounded offsets | Off / On | 90 / 120, 88 / 120 | 0 / 0 | 16,896 | 15,488 / 15,680 |

The scalar controls store the eight epilogue words from full launch offsets 104–135 into VGPR lanes before reduction and restore them near output. Those words hold the scale and bias pointers, bias type and stride, and activation alpha and beta. LTO on also spills three tile and address temporaries. This costs register-lane moves with zero private memory. Pairing avoids those moves and retains the same output calculation. Bounded offsets add about 2.1–2.3 KiB of text and keep the same 120 note VGPRs. [Resource notes and descriptor counts](gfx942-k1-row245-paired-resources.tsv) · [Scalar spill sites](gfx942-k1-row245-scalar-spills.tsv)

## Verification

Source row 245 is `0uR2vqwLf9dZ`, HHS K/K, 64×48, DepthU64, MFMA16×16×16, wave64, 4×1 waves and 1×3 fragments. It uses PGR2 and WGM1/XCC1. The native source uses one LDS bank and global reads of eight A or four B halves. The LLVM profile reuses row 281’s paired-read layout and guarded A/B addressing with the 64×48 tile. Its A and B staging groups each hold four FP16 values.

Both LTOs repeat the assembly, object and linked bytes, retain all 29 native metadata fields and preload 11 words at offset zero. Packed and external replay checks numerical output, untouched slots, workspace and bad A/bias records. A second campaign checks 56 dispatches across pinned native and all three LLVM arms. It covers mixed active-beta epilogues, odd pitches, full aligned K128/K256 and clipped 63×47 output with null C, beta zero and K129. The two archived scalar assembly controls retain their exact bytes.

## Run the comparison

Use the [row 281 toolchain, writer and catalog setup](gfx942-k1-row281-paired-lds.md). In that setup's writer environment, rebuild row 245 by adding `--row 245` to the native helper command and using a separate output directory. Then run from the component directory.

```bash
export ORIGINAL_ROW245="$stage/native-245/original.hsaco"
PREPARE_ONLY=1 bash bench/gfx942-row281-paired.sh verify row245
bash bench/gfx942-row281-paired.sh verify row245
bash bench/gfx942-row281-paired.sh time row245
```

The shared runner compares the pinned native kernel, paired reads, and paired reads with bounded offsets. It verifies both routes and both LTO cohorts before timing, runs all six order permutations and publishes samples after post-verification. The existing row 281 modes keep their previous arms and resource pins.

The same paired configuration also handles one pinned DepthU128 row. [Row 399 comparison](gfx942-k1-row399-paired-lds.md)
