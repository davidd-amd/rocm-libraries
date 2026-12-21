# gfx942 HHS row 399 paired LDS comparison

Pairing LDS reads and keeping one bank removes all scalar and vector spills for the 64×48 DepthU128 comparison. The candidate matches native output on both grouped routes. It reserves a little more LDS and reports roughly twice the native VGPR count. GPU timing is pending.

| Image | LTO | LDS bytes | Note SGPR / VGPR | Scalar / vector spills | Private bytes | Text bytes |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Pinned native | — | 32,256 | 76 / 99 | 0 / 0 | 0 | 18,688 |
| Held scalar one-bank | Off | 32,768 | 106 / 512 | 52 / 23 | 96 | — |
| Held scalar one-bank | On | 32,768 | 106 / 461 | 52 / 0 | 0 | — |
| Paired one-bank | Off | 33,792 | 88 / 200 | 0 / 0 | 0 | 19,264 |
| Paired one-bank | On | 33,792 | 88 / 208 | 0 / 0 | 0 | 18,944 |

The candidate descriptor reports 96 SGPRs and 257 VGPRs in each LTO mode. Register counts and instruction issues do not measure occupancy or device throughput. [Compiled resources and hashes](gfx942-k1-row399-paired-resources.tsv)

## What carries over from row 245

Source row 399 is `0uR2vqw9Ts68` in the same pinned HHS K/K catalog. It keeps four wave64s in a 4×1 wave group, 1×3 fragments per wave, PGR2, WGM1/XCC1, GSU1 and the full 144-byte v3 packet. The native global reads are eight FP16 elements for both operands. The reused LLVM staging uses four-half writes with the same 128-byte pad intervals and 16/32-byte A/B padding. At DepthU128 the A and B panels occupy 18,432 and 15,360 bytes. Their combined 33,792-byte footprint fits one bank and retains the original eight MFMA16 steps per full K block. The guard admits this geometry on gfx942 and keeps the previous depth and alignment checks for other paths.

Both LTO assemblies, objects and linked images repeat byte for byte. All 29 launch fields and the 11-word preload at offset zero match the pinned native image. CPU replay covers K127/128/129 and K255/256/257, grouped prefix, sparse records, active beta, mixed bias and activation, malformed A/bias records, workspace guards and untouched output. Each image matches 141,544 D values and 90,856 untouched slots across packed and external routes. The old row 245 paired images retain their assembly bytes. YAML selection for row 399 stays closed.

## Matched CPU instruction counts

| Packed fixture | Pinned native | Held scalar off / on | Paired off / on |
| --- | ---: | ---: | ---: |
| K256, 256 workgroups | 1,069,824 | 4,939,776 / 5,007,360 | 2,105,344 / 2,208,768 |
| K129, null C, one clipped tile | 4,628 | 16,900 / 17,092 | 10,096 / 10,476 |

All five images match values and guards across 40 dispatches, including both packed and external routes. Pairing cuts 56–57% of the K256 issue count and 39–40% on the K129 edge against the held scalar one-bank images. On K256 it matches native MFMA and LDS read counts, while it issues 40,960 global loads versus native's 28,672. The held LTO-off control issues 70,656 scratch instructions at K256. The paired images issue zero. These are simulator instruction counts on matched inputs. [Issue counts for every route and fixture](gfx942-k1-row399-wave-issues.tsv)

## Reproduce

Use the [row 281 toolchain and pinned writer environment](gfx942-k1-row281-paired-lds.md). Rebuild the native kernel with `--row 399` in the shared native preparation helper. Give it the same catalog and a separate output directory. Set `ORIGINAL_ROW399` to that directory's `original.hsaco`.

```bash
PREPARE_ONLY=1 bash bench/gfx942-row281-paired.sh verify row399
bash bench/gfx942-row281-paired.sh verify row399
bash bench/gfx942-row281-paired.sh time row399
```

The new cohort uses the same inputs and runner as row 245. It alternates native and paired order, verifies both packed and external routes before timing, and releases samples after both LTOs pass their post-timing checks. The held scalar images are CPU measurement controls.

The companion FP32-output experiment uses the [HSS row 399 recipe](gfx942-k1-row399-hss-paired-lds.md).
