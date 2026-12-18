# gfx1250 transposes B in LDS for K0 and K1

**Bottom line.** Both kernels now share a third B staging option. It loads B from global memory into LDS and gives LLVM two transposing LDS reads per WMMA, replacing 16 scalar LDS reads. On the aligned K0 fixture, it executed 13% fewer wave instructions than scalar reads from LDS. Direct global transpose executed fewer instructions again, while the LDS path used 16% fewer global-memory instructions than direct transpose. Physical GPU timing is pending.

| Aligned fixture, PGR1, O2, LTO off | Wave instructions | Global-memory instructions | LDS instructions |
|---|---:|---:|---:|
| K0, scalar LDS reads | 42,560 | 1,152 | 3,808 |
| K0, LDS transpose | 37,152 | 1,152 | 672 |
| K0, global transpose | 35,712 | 1,376 | 0 |
| K1 packed, LDS transpose | 5,978 | 223 | 132 |
| K1 packed, global transpose | 5,800 | 223 | 0 |
| K1 external, LDS transpose | 6,013 | 233 | 132 |
| K1 external, global transpose | 5,835 | 233 | 0 |

K0 uses four waves to share a 2,048-byte B tile. Workgroup barriers protect publication and reuse. K1 uses a single wave and a 1,024-byte B tile. The shared staging builder selects the LLVM intrinsic for the selected address space and supplies its result to the same WMMA code. The prefetch checks verify that younger global reads stay in flight until their corresponding WMMA and that both LDS read fragments feed the correct B operand.

## Verification

- K0 passed 96 linked rocJitsu profile dispatches covering aligned, N-edge, misaligned and K-tail inputs, including all three prefetch depths, two backend optimization levels and both device LTO settings.
- The K1 comparison ran 96 grouped profile dispatches, covering aligned and skewed groups plus 129-record inputs with only three nonempty matrices. Every output and padding slot matched the CPU expectation on both launch routes.
- All eight K1 LDS transpose builds matched the CPU oracle in 70,784 combined grid dispatches. The checks cover K tails, partial mapped grids and boundaries between late grouped records.
- The six focused CTests passed with device LTO enabled and disabled. The linked kernels retain their 176-byte K0 and 144-byte K1 launch layouts. Twelve pre-existing K0 profiles reproduced assembly, object and linked code-object bytes exactly.

[K0 profile counts](k0-model.tsv) · [K1 profile counts](k1-model.tsv) · [K0 global transpose baseline](../gfx1250-k0-global-transpose-20261217/README.md)

## Hardware comparison

Build a K0 manifest with `wide`, `wide-lds-transpose` and `wide-transpose` staging. For K1, build the generator with `TL_LLVM_GFX1250_K1_STAGING=wide-lds-transpose`, and use the same staging name with `bench/gfx90a-k1.py`. Verify against CPU GEMM and hipBLASLt before timing. [Build and timing commands](../../README.md)
