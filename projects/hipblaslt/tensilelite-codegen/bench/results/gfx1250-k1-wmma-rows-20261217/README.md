# gfx1250 K1 grouped WMMA row tiles

The 32×16 tile is a benchmark option. It ran about 16% fewer
wave instructions on the nine-record holdout, while it ran about
49% more on the three aligned records. The existing 16×16 tile stays
the default. Device timing will show whether fewer workgroups and
higher register use help on a particular workload.

| Packed fixture | Workgroups, 16×16 → 32×16 | Wave instructions, 16×16 → 32×16 | Change |
| --- | ---: | ---: | ---: |
| Three aligned records | 5 → 4 | 5,800 → 8,652 | +49.2% |
| Nine skewed records | 116 → 73 | 277,129 → 231,806 | −16.4% |
| 129 records, three nonempty | 5 → 4 | 18,177 → 14,990 | −17.5% |

Both images use direct transposing B loads and zero LDS for input
staging. The 16×16 image uses 68 VGPRs. The 32×16 image uses 92.
The table uses PGR1, AMDGPU O2 and device LTO off. The
[complete model results](profile.tsv) include external arguments
and PGR2.

The new tile uses the same WMMA builders as K0. It loads two A
fragments, reuses one B fragment and accumulates two rows of
16×16 output fragments. Packed launches derive the start of each
record's workgroup range from the image's tile. External launches
use the same tile in the host workgroup count and in device
record selection. Both retain the 144-byte dispatch packet.

## Correctness

Forty-eight 32×16 images passed linked ABI, determinism and
rocJitsu checks across six staging modes, both prefetch distances,
O1/O2 and device LTO on/off. Each checked both routes against CPU
GEMM and verified output padding. Coverage includes all K remainders through
six full K blocks, odd strides, addresses above 4 GiB, partial
grid prefixes, empty grouped records, and groups with up to 129
records. Eight direct-transpose images covered both prefetch distances, O1/O2,
and device LTO on/off. Those images passed 66,496 dispatches across
the packed and external routes, plus 288 record-boundary checks.
The CPU packet test checks field
offsets and packed workgroup starts for both tile heights. Replaying the 16×16 kernel
with a 32×16 packet leaves output cells unwritten and the oracle
rejects it. The hardware runner checks each image's dispatch grid
against the manifest and the record dimensions before accepting
a timing receipt.

## Reproduce

Use the gfx1250 generator built with
`-DTL_LLVM_GFX1250_K1_STAGING=wide-transpose` and the
[pinned tools](../../README.md). Create two images for the same
prefetch distance and verify the launch layouts.

```bash
for rows in 16 32; do
  python3 -B bench/gfx90a-k1.py --target gfx1250 --generator "$gen" \
    --llvm-bin "$llvm_bin" --build-only --staging wide-transpose --prefetch 1 \
    --tile-rows "$rows" --output "$run_dir/k1-row-${rows}"
done

python3 -B bench/gfx1250-k1-profile.py \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  --profile k1-16 "$run_dir/k1-row-16/verification.json" \
  --profile k1-32 "$run_dir/k1-row-32/verification.json" \
  --baseline k1-16 --output "$run_dir/k1-row-profile"
```

On a gfx1250 system, pass the model's `hardware-manifest.json` to
`bench/gfx90a-k1.py` with `--skewed-records` to verify both grouped
routes against CPU GEMM and installed hipBLASLt. After correctness
passes, use a fresh output directory and add `--rounds 31 --warmups 5`.
Run a separate comparison with `--aligned-records`.
