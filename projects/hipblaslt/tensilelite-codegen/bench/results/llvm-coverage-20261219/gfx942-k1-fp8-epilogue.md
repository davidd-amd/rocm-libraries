# gfx942 grouped FP8 optional output replay

**All 64 CPU replays passed.** The four pinned originals and four retained LLVM images agree on the mixed epilogue, the late-record control and the prior aligned/tail fixtures.

| Check | Native | LLVM LTO off and on |
| --- | ---: | ---: |
| Both routes, mixed epilogue and late control | 16/16 | 16/16 |
| Both routes, prior aligned and tail cases | 16/16 | 16/16 |

Dropping Clamp changes 1,343 packed and 1,339 external active D cells for FNUZ A, and 1,302 packed and 1,295 external for FNUZ B. The first record and every guard still match. [Per-case image hashes and counts](gfx942-k1-fp8-epilogue.tsv)

The 32×16 replay uses the original gfx942 catalog rows 35 and 258 with FNUZ on A or B, and the retained same-side LLVM images with device LTO on and off. Its edge fixture runs 40×19×129 GEMMs with two batches in each of two grouped records. The first record uses FP32 D-row bias and ReLU. The second uses FP16 D-row bias and Clamp with bounds −0.75 and 1.5. Both apply distinct A/B scalar scales, nonconstant M-row alpha vectors and beta 0.5.

The CPU oracle computes the dot product, multiplies alpha by scale A then B, applies the row vector, combines active beta with FP16 C, adds the bias and applies the activation before rounding D to FP16. Packed records encode a bias batch stride of 44 elements. External records use broadcast bias, with an explicit check that reserved byte 164 begins a zero four-byte word.

The late-record control drops Clamp from record two by zeroing its activation arguments and enum. Relative to the record, the three four-byte words begin at 128 for packed and 184 for external. The test checks independently computed unclamped D for record two, the original ReLU D for record one, and both full records and their guards. It requires a change confined to active cells of record two. Each edge trial checks 3,040 exact FP16 D slots, 672 untouched padding slots, 32 D guard slots and both full argument-record buffers and guards. That detects a payload error that changes output. The raw kernel still processes the replacement no-activation record.

The pinned original can read padding through the final packed bias stride.
The fixture allocates 88 elements and checks the four sentinel elements
after the last logical row. The external record leaves the four-byte word
at offset 164 zero and uses broadcast bias.

## Reproduce with CTest

Configure each device LTO build with the shared rocJitsu runner and gfx942
functional profile. Set `TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR` to the
directory of the four pinned images, named `row35-a.hsaco`,
`row35-b.hsaco`, `row258-a.hsaco` and `row258-b.hsaco`. The checker verifies
the SHA and all 31 launch fields before running a native kernel. With
the reference directory unset, it replays the generated LLVM kernels
against the same CPU calculations.

```bash
cmake -S "$source" -B "$build" \
    -DTL_ROCJITSU_GFX942_RUNNER="$runner" \
    -DTL_ROCJITSU_GFX942_CONFIG="$gfx942_profile" \
    -DTL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR="$references"
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx942-grouped-fp8-replay-[ab]$'
```

The earlier assembly checks still run without the simulator. This CPU
comparison covers the tested epilogue modes and the selected GSU1
packet. Automatic catalog selection and physical GPU timing remain open.
