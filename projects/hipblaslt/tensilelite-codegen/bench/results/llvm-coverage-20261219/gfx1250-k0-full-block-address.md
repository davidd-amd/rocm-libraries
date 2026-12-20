# gfx1250 aligned K0 uses the full-block K address

For the same 64×128×224 aligned PGR2 GEMM, the full-block address
option reduced issued wave instructions by **2.10% with device LTO off**
and **1.86% with LTO on** in rocJitsu. Both images produced identical
values and guards. The WMMA, memory wait and LDS counts stayed exact.
This is suitable for a matched device comparison. GPU runtime awaits
measurement.

## What the generator changes

The aligned pipeline puts A and B loads for three complete K blocks in flight
when `index + 3 <= full_steps`. It drains remaining full blocks under
`index < full_steps`. The general reduction helper still calculates
both the full-block and partial-tail addresses for each of those
loads. LLVM retained the full-versus-tail comparison and select in
each of the three optimized IR slots, along with the tail-only
address arithmetic.

The alternate path gives LLVM the same full-block address formula
directly under those existing conditions. The formula still rotates the
local split by stagger, applies the split's first-block and block-stride
values, and forms the byte addresses through the same load helpers.
The same original masked-tail builder runs once the full blocks finish.
This removes the repeated tail computations from aligned loads and
leaves the existing B publication and release fences in place.
[Reduction and address generation](../../../llvm-ordinary-reduction.cpp)

| Measured wave issues on the aligned fixture | LTO off, stock → full-block | LTO on, stock → full-block |
| --- | ---: | ---: |
| All instructions | 42,592 → 41,696 | 46,432 → 45,568 |
| Scalar and vector comparisons | 3,584 → 3,392 | 3,616 → 3,424 |
| `s_delay_alu` | 4,960 → 4,800 | 5,216 → 5,184 |
| WMMA | 224 → 224 | 224 → 224 |
| LDS operations | 3,808 → 3,808 | 3,808 → 3,808 |
| Barriers | 896 → 896 | 896 → 896 |
| Waits | 1,632 → 1,632 | 1,632 → 1,632 |

The LTO-off guarded fixtures execute the same number of instructions.
With LTO on, whole-kernel code allocation adds 32 issues on the shifted
and K-tail fixtures and 40 on the N-edge case, below 0.04% each.
Register resources remain 76 SGPRs and 88 VGPRs, with 2,048 LDS bytes
and zero scratch and spills. ELF text stays 18,688 bytes without LTO
and decreases from 18,688 to 18,560 with LTO.
[All issued counters](gfx1250-k0-full-block-address-instruction-counts.tsv) ·
[Linked code resources and hashes](gfx1250-k0-full-block-address-linked-resources.tsv)

## Verification and device setup

The pinned ROCm LLVM 22 SDK assembles and links the 176-byte v3 wave32 ABI
with all 33 ordered metadata fields intact. Within each variant,
IR, assembly, object and linked bytes repeat. Prefetch 0 and 1 are
byte-identical across the two builds. The aligned LDS prefetch check
still finds the same 6, 3 and 0 outstanding-load bounds. Standard
bounds-checked CPU replays cover the four measured cases, staggered
and pointer-array dispatch, split workspace planes, full and edge
epilogues, K4096/4097 and the 660-case prefetch grid in each LTO mode.

Configure the existing
LLVM generator as usual with the pinned ROCm 7.2.4 LLVM 22 SDK and
the following options. Build the `generator-llvm-ordinary` target.
The stock and candidate builds share all flags except the final one.

```sh
cmake -S . -B "$BUILD" -DBUILD_TESTING=OFF -DCMAKE_CXX_COMPILER="$HOST_CXX" \
  -DTL_LLVM_CONFIG="$LLVM_CONFIG" -DTL_LLVM_DEVICE_CLANG="$LLVM_BIN/clang++" \
  -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
  -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_LLVM_K0_WIDE_OPERAND=both \
  -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$LTO" \
  -DTL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING="$CANDIDATE"
cmake --build "$BUILD" --target generator-llvm-ordinary
```

For each LTO setting, use `CANDIDATE=OFF` for the stock generator and
`CANDIDATE=ON` for the alternate. Generate and link from both.
The kernels retain the same symbol and 128-thread launch.

```sh
"$BUILD/generator-llvm-ordinary" --emit-config k0 --target gfx1250 \
  --output "$OUT/kernel.s" --prefetch 2
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 \
  -filetype=obj "$OUT/kernel.s" -o "$OUT/kernel.o"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$OUT/kernel.o" -o "$OUT/kernel.hsaco"
```

In an existing gfx1250 correctness-first benchmark, compare matched
stock and candidate images on aligned output tiles using identical
shape, K, strides, warmups and measured order. An unaligned arm
checks that the guarded path behaves as expected. Device correctness
and timing are pending.
