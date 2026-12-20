# gfx950 HSS M/K Stream-K row 158

The 160×32 four-part kernel reuses [HSS K/K row 169](gfx950-stream-k-hss-row169.md)
with a different A address calculation. A is contiguous along M, so the
existing scalar LDS loader reads element `k * strideA + row` within
each batch. B remains contiguous along K. The typed configuration
selects those axes and shares the launch packet, queue, FP32 partials,
ordered fold, MFMA and epilogue.

The original writer and both device-LTO builds match 75,177 FP32 outputs
and 300,708 valid FP32 workspace values on four bounds-checked CPU
cases. The leading and batch strides of both inputs are aligned to eight
FP16 elements. The cases verify batching, edges, cancellation, workspace
guards, queue flags and D padding. Additional checks cover active beta,
scale, FP32 bias and ReLU, and null A/B with zero alpha. Both LLVM builds
leave buffers intact on seven malformed schedule packets. Swapping the
row 158 and 169 A layouts failed both negative controls.

The pinned host solver reproduces the same [six schedule words and
workspace sizes](gfx950-stream-k-four-parts.md#pinned-host-and-writer)
as row 169 with these shapes and grid limits. Both generated images match
all 41 native argument metadata fields in the 216-byte packet, use
13,188 bytes of LDS, and have zero scratch. The assembly, object and
linked image repeat within each LTO build. All 24 earlier Stream-K
profiles retain their assembly bytes in both LTO modes.

| Linked image | SHA-256 |
| --- | --- |
| Pinned TensileLite writer | `f6e78271f58ffbc2dfd563754bc633e70f9a79692540344ee0340361bc921541` |
| LLVM, device LTO off | `87f1773b1a88a18f1aeaeb4f7a2795f5468657c10e9bd534abbc55ef53531b50` |
| LLVM, device LTO on | `be9cb4a625ae02544859eca73a436b18c16da152a987567b084278395a083150` |

Use `gfx950_Cijk_Ailk_Bljk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml` at ROCm
Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`.
Its SHA-256 is `f3b1a542022906863b6f851ad74d86aa811f0d1585f6267aa0233cf56bcff4a2`.
Only row 158, UID `0uR2gHnfFCIg`, is admitted from this catalog for
four-part Stream-K. Named and catalog emission match. Physical GPU
correctness and timing remain pending.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row158-mk.s" --solution-index 158 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
