# Register alias and superclass lookup candidates

Four variants return the same register-query results as the pinned ROCm
LLVM build (`f58b06dce1f9c15707c5f808fd002e18c2accf7e`). Each AMDGPU
target covered 21,258 physical registers and 109,175 superclass queries.
The x86-64 control covered 391 registers and 388 superclass queries.

| Variant | Change |
| --- | --- |
| Local alias mask | Mark alias register IDs in a local bit vector and copy the set bits in order. |
| Thread-local alias mask | Reuse the same bit-vector storage across queries on one thread. |
| Cached superclass composition | Compute each right-hand subregister composition once per query and skip nonmatching class-mask intersections. |
| Combined | Apply the local alias mask and cached superclass composition together. |

For each target and variant, the existing [MIR query driver](../gfx90a-llvm-register-queries-20261216/register-mir-check.cpp)
hashes the complete ordered alias lists and the superclass results it
enumerates. The [parity table](query-parity.tsv) includes the counts and
both hashes. The [fixture](../gfx90a-llvm-register-queries-20261216/calls.ll)
is the same for all variants. Each patch applies to the pinned LLVM
source and is linked into a separate copy of the register-query driver.
