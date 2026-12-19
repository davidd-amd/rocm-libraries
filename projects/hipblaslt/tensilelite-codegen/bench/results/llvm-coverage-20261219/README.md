# LLVM GEMM coverage expansion

The standalone generator now builds grouped K1 on gfx942 and gfx1100.
Both kernel families accept alternate A/B layouts on five targets. The
launch packets retain their existing byte layouts, and the new storage
formats are explicit configuration options.

| Capability | Reuse and scope | Correctness proof |
| --- | --- | --- |
| Grouped K1 on gfx942 | The existing wave64 launch, routing, MFMA and output builders target gfx942. | The 144-byte ABI, both grouped routes, sparse records, mapped partial grids and injected pointer and bias faults passed in rocJitsu with device LTO on and off. |
| Grouped K1 on gfx1100 | The same grouped routing feeds the scalar wave32 WMMA16 path. The target uses prefetch 0 and device LTO off. | Both backend optimization levels passed grouped replay and the injected faults. The ABI uses 32 threads, a 144-byte launch packet and zero LDS. |
| Alternate A/B layouts | The configuration states which axis is contiguous for each operand. The scalar loaders use those axes while matrix multiplication and output stay shared. | Repeat builds match assembly, object and linked bytes. CPU replay checks non-square shapes, padding, odd strides, shifted addresses and pointer-array or grouped launches. |
| BF16 bias | Bias selector 7 converts BF16 to FP32 before the existing epilogue. | ABI, repeatability and linked CPU execution tested for K0 and K1 on gfx90a and gfx950 with LTO on and off. |
| FP16 C/D with FP32 accumulation | C loads widen to FP32 and the epilogue rounds D once for storage. The option supports direct output with one split. | Linked CPU tests cover exact FP16 stores, rounding ties, odd strides, padding and untouched output on unsupported split counts. They also exercise BF16 bias and FP16 C/D together. |
| Select real gfx950 catalog solutions | The YAML reader resolves a solution index and maps supported geometry into existing builders. | Origami indices 54, 55 and 62 produce identical assembly to the corresponding named LLVM configurations. The frozen K0 input reproduces its prior bytes. |

K0 is ordinary GEMM and K1 is grouped GEMM. The default A layout has
K contiguous. The default B layout has its free matrix axis contiguous.
This request keeps K contiguous for both operands. The supplied strides
are measured in elements of each operand.

```bash
"$build/generator-llvm-ordinary" --emit-config k1 --target gfx942 \
  --output "$out/k1-b-k.s" --operand-layout b-k
```

The choices are `a-free`, `b-k` and `a-free-b-k`. They select scalar
operand loads. The new output options are `--bias-format bf16` and
`--cd-format f16`. Physical device comparisons for these variants remain
open.

The operand-layout sweep produced **60 distinct linked binaries** from
60 configurations. All 447 correctness launches passed, and all 84
grouped pointer and bias perturbations were detected. Each result is
tied to the assembly, object and code-object hashes.
[Results by configuration](operand-layouts.tsv)

## gfx1250 layouts and mixed precision

The gfx1250 wave32 path now reuses the scalar operand loaders for
alternate layouts even in builds that enable wide staging. Across both
device LTO modes, the sweep covered 108 configurations and produced
108 distinct binaries. All 918 rocJitsu launches and 216 negative
controls passed. The larger tiles use prefetch 1 or 2. The base tiles
also cover prefetch 0.
[gfx1250 results](gfx1250-operand-layouts.tsv)

BF16 A/B uses the CDNA MFMA16 instruction and the same 16-bit staging
as FP16. FP16 and BF16 C/D widen C for the FP32 epilogue and round once
when storing D. That direct-output path requires a split count of one.
The raw replay encoded the expected storage bits separately, then
dispatched the actual linked binaries. Across gfx90a, gfx942, gfx950,
gfx1100 and gfx1250, 264 distinct layout and precision combinations
passed 2,244 buffer-checked launches and detected 528 injected faults.
BF16 A/B was exercised on the three CDNA targets. The wave32 tests
used FP16 A/B with either narrow C/D format.
[Mixed-precision results](mixed-precision-layouts.tsv)

## Catalog coverage

The gfx950 inspector applies the same request validation as generation.
It accepted **14 of 1,307 solutions** from ten pinned catalogs. The
accepted set includes all four A/B layouts and one FP16 C/D solution
with a split count of one. Geometry was the largest remaining first
rejection, followed by the FP16 C/D split requirement and BF16 input
rows that need a different matrix-instruction shape. Counts describe
these ten input files.
[Catalog paths, hashes and per-file results](k0-catalog-coverage.tsv)

```bash
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$catalog"
```

## Reproduce the operand-layout sweep

Use the pinned [rocJitsu build](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu).
Set `sim` to the functional configuration matching the target and set
`vm.target` to that target. For gfx1100, configure the generator with
device LTO off. Run from the codegen component.

```bash
python3 -B bench/verify-operand-layouts.py \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" --target "$target" \
  --output "$out/layout-$target"

# Example for BF16 A/B and BF16 C/D on a CDNA target.
python3 -B bench/verify-operand-layouts.py \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" --target "$target" \
  --base-tiles-only --precision bf16 bf16 --output "$out/bbs-$target"
```

[GPU campaign and outstanding device results](../k0-k1-gpu-shortlists-20261218/README.md)
