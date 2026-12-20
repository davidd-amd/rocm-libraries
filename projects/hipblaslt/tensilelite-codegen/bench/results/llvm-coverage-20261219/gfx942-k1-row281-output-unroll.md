# gfx942 row 281 bounded addresses and fixed-four output

The fixed-four output loop reduces K256 CPU-replayed wave instructions by **10–14%** after bounded operand addressing and leaves LDS, VGPRs and SGPRs unchanged. It adds about 4.3 KiB of instruction text, a 27–28% increase over the bounded image. Both are explicit comparison options for the same pinned native row. GPU timing is pending.

| K256 packed, 256 workgroups | Pinned native | Paired reads | Bounded offsets | Bounded plus output unroll |
| --- | ---: | ---: | ---: | ---: |
| LTO off | 1,019,136 | 1,831,424 | 1,664,512 | 1,497,600 |
| LTO on | 1,019,136 | 1,869,824 | 1,737,728 | 1,491,968 |

| LTO | Paired `.text` bytes | Bounded `.text` bytes | Unrolled `.text` bytes | Bounded and unrolled note VGPR / SGPR |
| --- | ---: | ---: | ---: | ---: |
| Off | 13,312 | 15,488 | 19,840 | 132 / 92 |
| On | 13,632 | 15,808 | 20,096 | 152 / 74 |

Both new images reserve 22,784 bytes of LDS and zero private or spill bytes. The native row uses 14,660 bytes of text and 23,040 bytes of LDS. [Original row and toolchain pins](gfx942-k1-row281-paired-lds.md)

## What the generator reuses

The shared LDS reduction chooses the guarded operand path once per tile. If the tile is complete and both aligned A/B byte spans fit the 32-bit offset, the load has a uniform 64-bit base and a 32-bit per-lane byte offset. The same reduction has a 64-bit address path for other inputs.

The shared output builder unrolls exactly four accumulator elements per fragment and guards each column before reading C or writing D. CPU traces show 8,192 stores in both forms. The counted loop reaches two store PCs 4,096 times each. The unrolled loop reaches eight store PCs 1,024 times each. On the K128 and K256 fixtures, the A/B load counts, paired LDS reads and barrier counts are unchanged. [Matched CPU counts](gfx942-k1-row281-output-unroll-issues.tsv) · [Executed store PCs](gfx942-k1-row281-output-unroll-store-pcs.tsv)

## Correctness and scope

- Both device LTO settings repeat assembly, object and linked image bytes. The original YAML row 281 still selects the earlier default, and the paired CLI preserves its recorded image bytes.
- The pinned original and all six paired, bounded and unrolled images check the same 15×127 beta-zero, null-C fixture with odd A/B strides and a K129 tail. Each packed and external launch writes all 1,905 valid cells and preserves 913 padding slots and the D guards.
- Active beta, mixed epilogues, edge and tail records, and the unlaunched prefix match the pinned original. The bounded and unrolled images also pass first-tile checks with high GPU addresses and a logical A or B span above 4 GiB. The bounded trace confirms the 32-bit load form is used on aligned K128/K256 and skips odd-stride and oversized inputs. Huge-span probes cover the first tile.
- The fixed gfx942 HHS profile accepts its full 144-byte standalone-v3 packet and 124-byte packed or 196-byte external records. Validation rejects six neighboring layout, precision, depth and geometry configurations if given these options. It also rejects partial bounded options, altering the output loop, changing LDS banks or padding, using the compact packet, and requesting either ID on gfx90a, gfx950, gfx1100 or gfx1250.

## Run the matched comparison

Build the pinned original using the [row 281 instructions](gfx942-k1-row281-paired-lds.md), then set `ORIGINAL_ROW281` and run both modes from the component directory.

```bash
bash bench/gfx942-row281-paired.sh verify offsets
bash bench/gfx942-row281-paired.sh time offsets
```

Use `PREPARE_ONLY=1` to build and compare the pinned images on the CPU. The four-arm cohort compares native, paired, bounded and bounded plus output unroll in a balanced 12-round schedule. It verifies every arm and both packed/external launch routes, including the null-C case, before timing. It checks samples and publishes both LTO timing files after post-verification. The previous command without `offsets` still compares native, two-bank default and paired reads.
