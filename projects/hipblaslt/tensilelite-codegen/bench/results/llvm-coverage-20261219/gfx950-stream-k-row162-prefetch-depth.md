# gfx950 row 162 register copies and prefetch depth

On the dense replay, one block of 24 register copies accounts for
**2,949,120 moves**, or **88.5–89.4%** of the plain vector moves in the
32-byte A-pad profile. The copies carry the prefetched operands
into the next reduction iteration. One-panel lookahead removes the
block and reduces total wave instructions by **12.5–13.5%** across
the two device LTO builds.
Both builds match the CPU output and workspace oracle exactly.
GPU runtime remains unmeasured.

## From LLVM IR to the copy block

The LLVM LDS reduction builder carries six vectors of eight FP16
values from one iteration to the next with prefetch 2. Five vectors contain A values and
one contains B. Each occupies four VGPRs. The optimized IR has six
`<8 x half>` loop-carried PHIs. One of those is shown here.

```llvm
%lds.carried = phi <8 x half> [ %854, %lds.prefetch.ready.wide ], [ %813, %lds.publish.wide ]
```

With LTO off, the global loads of the younger panel write
`v[100:123]`. The current panel publication uses `v[76:99]`.
After those LDS writes, LLVM copies the younger panel into the
older panel's registers and branches back to the loop.

```asm
v_mov_b32_e32 v99, v123
v_mov_b32_e32 v98, v122
; Twenty more moves continue the same register mapping here.
v_mov_b32_e32 v77, v101
v_mov_b32_e32 v76, v100
```

The CPU profiler records the actual address of each issued move.
All addresses map to decoded ELF instructions with relocation
`0x10000`, and their totals match the unmodified mnemonic counts.
The block at ELF addresses `0x6c20–0x6c7c` with LTO off and
`0x6db0–0x6e0c` with it on executes 122,880 times in each build.
Another 81,920 moves per build feed a 64-bit multiply/add within
their basic block. The 24-copy block explains the largest count
directly.

The app's prefetch-1 selection copies the same A32 configuration
and changes `prefetch_global_read` to `next_block`. The existing
LLVM reduction publishes those loaded operands within the same
iteration, so the six loop-carried operand PHIs and their copy
block disappear. Both arms use the same 64-element physical panel,
LDS padding, A/B layouts, launch packet, workspace protocol and
output builder.
[32-byte A-pad control](gfx950-stream-k-row162-a-lds-padding.md) ·
[LLVM LDS reduction builder](../../../llvm-lds-reduction.cpp)

## Matched CPU replay

The compiler is ROCm 7.2.4 AMD LLVM 22. The source is ROCm Libraries `1e4cc26751645fa4a408bb01434955d9e50dd2f5`
with the A32 patch. Control images match the earlier A32 code
objects byte for byte. The 2560 × 1024 × 4096 case uses 256 workgroups
and checks 2,621,440 output values, 10,485,760 FP32 partials and
memory guards. These are issued wave instructions counted by rocJitsu
on the CPU. The replay enabled memory bounds and wait checking.

| Dense counter | LTO off, prefetch 2 → 1 | LTO on, prefetch 2 → 1 |
|---|---:|---:|
| Total wave instructions | 24,577,228 → 21,255,324 | 26,012,236 → 22,767,624 |
| `v_mov_b32_e32` | 3,300,352 → 312,320 | 3,333,376 → 345,344 |
| `v_mov_b64_e32` | 520,192 → 397,312 | 520,192 → 397,312 |
| Plain 32-bit moves per 1,000 MFMA | 2,518 → 238 | 2,543 → 263 |
| `s_waitcnt` | 2,368,768 → 2,368,768 | 3,097,856 → 3,113,216 |

Each run issues 1,310,720 MFMA instructions, 2,643,200 LDS instructions,
786,432 `global_load_dwordx4` and 307,200 barriers. Prefetch 1 leaves
these counts unchanged.

Both builds use 30,212 LDS bytes and zero private scratch and
vector spills. The reported vector-plus-accumulator register count
changes from 408 to 360 with LTO off and from 399 to 351 with it on.
The AGPR count falls by 48 in each case. Reported scalar spills rise
from 102 to 107 and from 103 to 108 respectively.

The focused tests preserve all 41 launch fields and the 216-byte
packet. Both settings also pass the ordered fold, seven invalid
schedules, active epilogue, zero-alpha null A/B, and the 22 extra
aligned, edge, tail and misalignment traces. The 72 older assembly
checks match byte for byte. The two named C++ requests reject a
mismatched prefetch depth. Each LTO build produces identical assembly,
object and linked code object on a second generation.

| Device LTO | Prefetch-2 A32 linked SHA-256 | Prefetch-1 A32 linked SHA-256 |
|---|---|---|
| Off | `797f74ce8cff2407e88829ba97bc717d3f466aa3377209e3b8634b36b404dec4` | `6ff38a2bce6356b0f9ea2d70d73d03e217414c6ba255186f6e547bf8feb820f5` |
| On | `06dbe5d32e63d3bb4db79a8aa6554b03acbbea6a9c7ead2888bd9a2a9936a2bb` | `9a60185237e8c0111d755d674aa08f00feb2a0e46991daf706afd9512b2bbf1f` |

## One device comparison

Compare prefetch 1 directly with prefetch 2 on the same A32 profile,
using the same compiler, LTO build, dense problem, launch packet and
balanced timing order. Verify output, workspace and guards on the
edge and dense cases before timing. The paired comparison measures
the effect of fewer copies and a shorter lookahead. GPU runtime is
unmeasured.

The existing A32 request rejects a trailing `--prefetch 1` on both
builds. The new named request makes the one-panel arm explicit.

```bash
configuration=k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32
"$build/generator-llvm-ordinary" --emit-config "$configuration" \
  --target gfx950 --output "$out/a32-pgr2.s"
"$build/generator-llvm-ordinary" --emit-config "${configuration}-pgr1" \
  --target gfx950 --output "$out/a32-pgr1.s"
```

Use the same pinned original and symbol from the
[A alignment comparison](gfx950-stream-k-row162-a-lds-padding.md#compare-both-a-layouts-on-gfx950).
Run this block separately for each device-LTO build. The runner checks
both shapes before recording timing and repeats the dense correctness
check before printing samples.

```bash
set -euo pipefail
for mode in pgr2 pgr1; do
  "$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
    "$out/a32-$mode.s" -o "$out/a32-$mode.o"
  "$LLVM_BIN/ld.lld" -shared --no-undefined "$out/a32-$mode.o" -o "$out/a32-$mode.hsaco"
done
images=("$original" "$original_symbol" "$out/a32-pgr2.hsaco" "$out/a32-pgr1.hsaco")
"$out/k0-bench" --stream-k-row162-prefetch-depth verify "${images[@]}"
"$out/k0-bench" --stream-k-row162-prefetch-depth time "${images[@]}" 12 120 \
  | tee "$out/timing-prefetch-$lto.partial.tsv"
mv "$out/timing-prefetch-$lto.partial.tsv" "$out/timing-prefetch-$lto.tsv"
sha256sum "$original" "$out/a32-pgr2.hsaco" "$out/a32-pgr1.hsaco" > "$out/images-prefetch-$lto.sha256"
```

Evaluate `pad-a32-pgr1` against `pad-a32-pgr2` in the same round
of `row162_prefetch_depth_sample`. Use the original as the timing
anchor across compiler and device configurations.
