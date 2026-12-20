# gfx1250 row 246 with eight parallel K partials

Both LLVM builds reproduced all 8,192 FP32 workspace values from the
original writer. The original converter consumed those planes and
produced all 1,024 expected FP16 output values. The main kernel leaves D
untouched, and the converter leaves workspace unchanged.

| Forced row 246 launch | Value |
| --- | --- |
| Shape | M32, N32, K4096, batch 1 |
| Main grid and workgroup | 8 groups, 128 threads per group, wave32 |
| Main launch ABI | 216 bytes, 41 ordered v3 arguments |
| Split planes | 8, indexed by `split * 1024 + row + 32 * column` |
| Host-selected converter | `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1` |
| Converter grid and workgroup | 4 groups, 256 threads per group |
| Output check | Exact FP16 values with alpha 0.5 and beta 0.25 |

The pinned 96-CU Origami policy retains this parallel schedule at
32,768 bytes of available workspace. At 32,767 or zero bytes it chooses
one workgroup and the host selects tree reduction. The separate
M32, N32, K192, batch 4,096 Equality launch continues to use its own
tree schedule. [Equality launch](gfx1250-static-row246-equality.md)

The named LLVM configuration gives the shared StaticGrid scheduler
eight contiguous K blocks per workgroup. The existing WMMA builders
accumulate a partial tile and the existing workspace output builder
writes its FP32 plane. The host conversion contract selects the native
converter and packs its original arguments. The main rejects nonnull
flags, an inconsistent split count or a different C and workspace
address before writing. Each build repeats its assembly, object and
linked image byte for byte. Thirty-seven earlier configurations retain
their assembly in both LTO modes.
[Converter argument contract](../../../app/k0-conversion-contract.hpp)

## Repeat the CPU check

The reference comes from TensileLite revision
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`, Equality solution 246
(`0uZr0wPdj0Ok`). Use its generated helper sources with the writer's
default conversion cap of 16. Build for gfx1250 with ROCm 7.2.4 and
retain the code object containing the PostGSU8 VW1 symbol. The native
main and converter code object hashes from the pinned check are below.

| Original code object | SHA-256 |
| --- | --- |
| GEMM | `870e6eccab357e1f05d99f5c2a8b75c19d8176565c755951962a60af77e50812` |
| Converter | `07661366263396fc9c688df4d4e9d14d447ad0098b41809eceedae9ea65e5b77` |

Set `TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER` to that converter's HSACO when
configuring each device LTO build with rocJitsu enabled. Run the
reduction and conversion contract checks together.

```sh
cmake -S . -B "$build" -DTL_ROCJITSU_GFX1250_PARALLEL_CONVERTER="$converter"
ctest --test-dir "$build" --output-on-failure --no-tests=error \
  -R '^(llvm-k0-gfx1250-static-parallel-kk(-rocjitsu)?|gsu-workspace-test)$'
```

The replay checks the main workspace and invalid packets by default.
With the converter supplied, it also checks final D and unchanged
workspace. This named launch has CPU functional evidence. Hardware
timing is pending.
