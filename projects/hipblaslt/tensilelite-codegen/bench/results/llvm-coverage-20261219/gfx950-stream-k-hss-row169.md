# gfx950 HSS K/K Stream-K row 169

The 160×32 four-part kernel reuses the existing scalar LDS loader and
FP32 workspace fold. Row 169 keeps A contiguous along K and changes B
from contiguous along N to contiguous along K. The typed configuration
makes B's address calculation `column * leading_stride + k`. The launch
packet, queue, MFMA and epilogue use the existing implementations.

Both LLVM device-LTO builds match the pinned writer's 41 argument
metadata records and 216-byte launch packet. All three images matched
75,177 FP32 outputs and 300,708 valid FP32 workspace values on four
bounds-checked CPU workloads. Each case used operand leading and batch
strides aligned to eight FP16 elements. The cases cover batches, odd
M/N/K edges, cancellation, queue flags, workspace guards and D padding.
The epilogue also matched with active beta, scale, FP32 bias and ReLU,
and with null A and B at zero alpha. Each LLVM image left the buffers
untouched on seven malformed schedule packets. The swapped physical
layouts fail both negative controls.

The pinned host's `StreamK::Dynamic::computeSplit` and `partIterRange`
reproduce the [row 162 launch words and workspace sizes](gfx950-stream-k-four-parts.md#pinned-host-and-writer)
for the four test shapes and grid inputs. Row 169 changes operand storage
while using the same eight queue counters and arrival flags.

| Linked image | SHA-256 |
| --- | --- |
| Pinned TensileLite writer | `49d6bdc11adf6456ca1914dfc605e4766d7f5e6824543fafcdfd63733edebc34` |
| LLVM, device LTO off | `a430fe4d85b3ed88ffbde0f2ff0d550138ef271db9c362ddc879120d2ad03a4d` |
| LLVM, device LTO on | `9e00e357fab532373c0a863967450a01802fcbec8918e5f27462cc786e31638f` |

Both LLVM images use 13,188 bytes of LDS and zero scratch. Assembly,
object and linked image repeat byte for byte within each LTO mode.
All 23 earlier Stream-K profiles retain their assembly bytes in both
builds. Physical GPU correctness and timing remain pending.

Use `gfx950_Cijk_Alik_Bljk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml` at the pinned
ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`.
Its SHA-256 is `e06812b5dd45ebb39e9d1abf50f957a5396b4f9fb4e6e5173ec7cd3cbf64dc6c`.
Only row 169, UID `0uR2gHv9yHsG`, is accepted from this catalog for the
four-part profile.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row169-kk.s" --solution-index 169 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
