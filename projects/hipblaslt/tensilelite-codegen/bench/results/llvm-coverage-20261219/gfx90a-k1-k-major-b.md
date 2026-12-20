# MI210 grouped GEMM with K-contiguous LDS for B

Both 128×16 and 16×128 LLVM kernels can use 64-bit global loads and 64-bit LDS reads and writes for both operands. The new B layout fits the existing one-bank allocations. In aligned K256 CPU replay, LDS read issues drop by 50% and 67% from the wide-A control. The pinned native kernels still issue half as many LDS reads by using 128-bit reads. MI210 timings are pending.

## What changes

For one lane, four adjacent FP16 values of B share a column and consecutive K coordinates. The wide-A control places them at LDS element indices `k * N + column`. Four values at one column are spread across four LDS rows. The opt-in kernel uses `column * 64 + k`, which places the four values next to each other in LDS. It reuses the checked global fetch and the vector LDS publisher, and shares the padded four-half fragment reader with A.

The MFMA lane still requests the same B column and K position. DepthU64 makes each B column 128 bytes before 32 bytes of padding. Every four-half group stays on an 8-byte boundary within that interval. B still starts at byte 17,408 or 2,176 and the full workgroup allocations are 19,968 or 22,656 bytes. The publication and reuse barriers still surround each panel. This applies to the individual halfword-load fallback as well.

## K256 CPU replay, 256 workgroups

Wave instruction issues below are from the external argument route. Paired values show device LTO off/on. The native images are compact HHS rows 123 and 170. Both generated arms preserve their 104-byte launch layout and use zero scratch.

| Tile | Arm | Global loads | LDS reads | LDS writes | Waits, off/on | VGPRs, off/on |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 128×16 | Native | 45,056 | 24,576 | 36,864 | 62,976 | 49 |
| 128×16 | Wide A | 57,344 | 98,304 | 36,864 | 89,600 / 89,600 | 140 / 136 |
| 128×16 | K-contiguous B | 45,056 | 49,152 | 36,864 | 114,176 / 115,200 | 136 / 136 |
| 16×128 | Native | 45,056 | 24,576 | 36,864 | 67,072 | 49 |
| 16×128 | Wide A | 143,360 | 147,456 | 36,864 | 74,240 / 78,336 | 140 / 140 |
| 16×128 | K-contiguous B | 45,056 | 49,152 | 36,864 | 62,976 / 61,952 | 136 / 136 |

The opt-in uses `ds_read_b64` for a four-half fragment. Native `ds_read_b128` moves eight halves per issue. The layouts and scheduling therefore still differ even where the global load counts match. The taller generated tile also issues more waits than wide A. The instruction traces describe those differences. [Wave counts](gfx90a-k1-k-major-b-wave-issues.tsv)

## Verify and time on MI210

Use the pinned originals and toolchain setup from the [single-bank device recipe](gfx90a-k1-single-bank-lds-device.md).

```bash
K_MAJOR_B=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
K_MAJOR_B=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The four matched arms are native, default two-bank LLVM, wide-A write64, and K-contiguous B with wide global A and B. K128 and K256 each use the existing eight-record, 256-workgroup launch. Each sample label identifies its K, launch route, round, position and arm. The output directory and cohort labels identify tile and device LTO. Compare matched samples within each cohort.

The prepared assembly, assembler object and linked image must repeat byte for byte and match pinned hashes. Both packed and external routes verify every output value, padding, allocation guards and argument records. The verification-only prefix case keeps two records in the packet and dispatches one workgroup. The first record uses a B address aligned to 8 bytes and the second record's D allocation stays pristine. All four cohorts must finish correctness checks before timing. The runner verifies each sample and publishes the timing samples after its final correctness pass.
