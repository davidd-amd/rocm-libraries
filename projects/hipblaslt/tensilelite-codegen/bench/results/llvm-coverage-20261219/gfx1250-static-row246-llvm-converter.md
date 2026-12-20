# LLVM generates both stages of gfx1250 row 246

Both LTO builds reproduce the pinned native pair's 8,192 unscaled
FP32 workspace values and 1,024 FP16 outputs for M32, N32, K4096 and
batch 1. The standalone generator now emits the converter too.
[Pinned native pair and launch](gfx1250-static-row246-parallel.md)

The converter keeps the native PostGSU8 VW1 symbol and matches all five
explicit and 13 implicit argument records in its 384-byte AMDHSA
segment. It sums eight FP32 planes in writer order, applies alpha and
beta, and narrows once when storing D. The same AMDGPU compiler
pipeline generates instructions and metadata. Device LTO applies
without linking the GEMM tile-count helper into the converter.
[Converter IR builder](../../../llvm-output-conversion.cpp)

| CPU check | Both LTO builds |
| --- | --- |
| Direct output | 2,048 exact FP16 values across active beta and negative-zero beta |
| Rounding | Ordered cancellation makes a reordered reduction observable |
| Addressing | Padded C and D, guards intact, C unmapped when beta is negative zero |
| Invalid packets | Wrong split count, workspace stride, pointer-array batches and activation leave output unchanged |
| Complete launch | Eight unchanged workspace planes after conversion and exactly 1,024 final D values |
| Determinism | Assembly, object and linked image repeat byte for byte |
| Existing assemblies | 21 previously checked inputs remain byte-identical |

```sh
"$build/generator-llvm-ordinary" --emit-converter k0-32x32-wmma32-static-parallel-kk \
  --target gfx1250 --output "$out/converter.s"
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
  "$out/converter.s" -o "$out/converter.o"
"$llvm/ld.lld" -shared --no-undefined "$out/converter.o" -o "$out/converter.hsaco"

ctest --test-dir "$build" --output-on-failure --no-tests=error \
  -R '^llvm-k0-gfx1250-static-(parallel-kk|parallel-converter)(-rocjitsu)?$'
```

| Device LTO | LLVM converter linked SHA-256 |
| --- | --- |
| Off | `101ae63db6fc8edcfd2bf93d58461b71a4841cc79d5459e88d9f61d756839d9e` |
| On | `e73144eea7abdf6f8955f4d1ef7e56eecda8a754177d6007768268ee401ddf8b` |

The generated converter covers the named eight-plane, one-batch
launch. The main also matches the pinned writer for positive and
negative zero alpha with A and B unmapped. Both write positive zero
to plane zero and preserve the other seven planes. The converter
produces 1,024 beta-only D values. The shared packet fixture checks
the entire workspace and every guard.
[Device verification and paired timing commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)
