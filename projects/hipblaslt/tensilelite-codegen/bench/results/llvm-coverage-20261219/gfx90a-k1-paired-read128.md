# MI210 grouped GEMM with paired 128-bit LDS reads

The paired LLVM kernel matches the native's 24,576 LDS read issues on the aligned K256 replay for both tiles, half the K-contiguous B count. It adds 1,024 bytes of LDS to 128×16 and 128 bytes to 16×128. Total simulated wave issues fall by 1.2–2.2%, depending on tile and device LTO. MI210 hardware timing is pending.

## How one read feeds two MFMA steps

Two successive MFMA16 instructions from one lane each consume four FP16 values. For the same row or column in the earlier LLVM layout, those fragments start 32 bytes apart. The paired layout places those same four-half fragments in the low and high halves of one aligned 16-byte group. LLVM reads that group with `ds_read_b128` and forwards each half to its original MFMA step. The global loads, scalar fallback, shared MFMA builder and one-bank release loop still serve both shapes.

The native source uses a K-contiguous row or column and groups a different set of K coordinates per MFMA step. For lane group 1 and the first K32 pair, the native halves contain K=8–11 and K=12–15. LLVM's halves contain K=4–7 and K=20–23. The LLVM LDS permutation preserves its original ordering. Both layouts cover all K values of each panel across the wave. A's row pitch grows from 136 to 144 bytes to align every pair to 16 bytes. B's pitch stays 160 bytes.

## Aligned K256 CPU replay

Counts are wave instruction issues from the external route over 256 workgroups. Paired values represent device LTO off/on. Native and paired use 24,576 `ds_read_b128` per shape. K-contiguous B uses 49,152 `ds_read_b64`. The new kernel still issues 36,864 LDS writes and 45,056 global loads.

| Tile | Variant | LDS bytes | Total wave issues, off/on | Waits, off/on |
| --- | --- | ---: | ---: | ---: |
| 128×16 | Native | 23,040 | 984,320 | 62,976 |
| 128×16 | K-contiguous B | 19,968 | 1,994,240 / 2,057,728 | 114,176 / 115,200 |
| 128×16 | Paired read128 | 20,992 | 1,955,328 / 2,033,152 | 97,792 / 98,816 |
| 16×128 | Native | 23,040 | 1,011,968 | 67,072 |
| 16×128 | K-contiguous B | 22,656 | 1,925,632 / 2,010,624 | 62,976 / 61,952 |
| 16×128 | Paired read128 | 22,784 | 1,882,624 / 1,971,712 | 46,592 / 45,568 |

Both shapes have zero scratch. The linked code object's `.vgpr_count` metadata goes from 136 to 132 in both LTO builds. The descriptor directive `.amdhsa_next_free_vgpr` also goes from 136 to 132 for 128×16. On 16×128 that directive is 169 in both configurations. In a K1 or K16 tail the paired kernel reads both halves of the initialized LDS fragment. The original uses a narrower read there. [Wave counts including tails](gfx90a-k1-paired-read128-wave-issues.tsv)

## Verify and time on MI210

Use the two pinned native images and compiler setup from the [single-bank device recipe](gfx90a-k1-single-bank-lds-device.md).

```bash
PAIRED_READ128=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
PAIRED_READ128=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The matched arms are native, default two-bank LLVM, K-contiguous B, and paired read128. Preparation checks exact image hashes, launch metadata, deterministic bytes, the 128-bit LDS read and fixed LDS size. All four arms run the same asymmetric fixture, B+8-byte verification prefix, and aligned K128/K256 fixtures across packed and external routes. The prefix sends two records and dispatches one workgroup. The runner checks that the unlaunched record's complete D allocation remains pristine. Samples cover K128 and K256 separately and publish after correctness checks.

## Reuse with the full HSS launch packet

The same staging and reduction library accepts two more named configurations
with FP32 C/D. The app selects the existing 144-byte packet, with 124-byte
packed records and 196-byte external records. The pinned HSS rows 123 and
170 match all 29 launch fields in both LTO builds. Exact CPU replay includes
mixed epilogues, K128, K256, a B pointer aligned to eight bytes and a prefix
dispatch that preserves the rest of D. [Images and reference rows](gfx90a-k1-paired-read128-hss.tsv)

The named 128×16 request is `k1-128x16-mfma16-k-k-depth64-lds1-paired-read128`.
Use `16x128` for the other orientation. The pinned YAML solutions still
select their default images. The paired GPU recipe uses the compact HHS
fixtures.
