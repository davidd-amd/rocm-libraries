# LLVM GEMM coverage expansion

The standalone generator now builds grouped K1 on gfx942 and gfx1100.
Both kernel families accept alternate A/B layouts on four targets. The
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
```

[GPU campaign and outstanding device results](../k0-k1-gpu-shortlists-20261218/README.md)
