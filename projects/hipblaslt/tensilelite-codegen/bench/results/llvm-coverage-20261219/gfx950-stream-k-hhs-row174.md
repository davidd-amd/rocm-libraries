# gfx950 HHS Stream-K row 174

The LLVM generator reuses the 64×32 HSS workspace indexing and the
[row 161 HHS output layout](gfx950-stream-k-hhs-row161.md) for
Origami row 174. Each workspace lane slot groups two FP32 partial values.
The same ordered fold feeds the FP16 epilogue. LLVM currently emits separate
loads and stores for each component of the packed workspace. Hardware
correctness and timing remain pending.

The pinned writer and both device-LTO builds passed four bounds-checked
CPU replay cases with 75,177 FP16 outputs, exact FP32 partials and queue
flags. A fifth case encodes row, column, batch and part into each partial.
It checks 13,510 outputs and catches transposed or interleaved workspace
slots. Additional fixtures verify both FP32 and FP16 bias, active beta,
scale, fused ReLU, and null A/B at zero alpha. Both generated images
preserve D, workspace and flags for all seven malformed schedules.

| Linked image | SHA-256 |
| --- | --- |
| Pinned TensileLite writer | `091cf66ab56e4880728876c45a7f23d205fd35cdce56fa7181d514524b20e476` |
| LLVM, device LTO off | `f080b8a88c5a50d8a847e4994e32732e77c87de7bfc90af00c8edb1d7c1a3105` |
| LLVM, device LTO on | `b2a17e318d4ccf1fb1c02058944c3c5757fe9f2b5831a4c55f5ea2c477c950c4` |

The generated 216-byte launch packet matches all 41 original argument
metadata records. The generated kernels use wave64, 256 threads, 6,660
bytes of LDS and zero scratch. Assembly, object and linked code object
repeat byte for byte within each LTO mode. Existing HSS 64×32 and 128×32,
BSS 160×32 and HHS row 161 assembly also match their previous output in
both modes.

Use the same pinned catalog as row 161. Select row 174 with UID
`0uR2gHqai5wH`, or named profile `k0-64x32-sk5-split4-depth128-hhs`.
Only those two HHS rows are admitted from that catalog in four-part mode.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row174-hhs.s" --solution-index 174 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
