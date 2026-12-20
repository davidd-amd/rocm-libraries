# gfx950 row 162 with 32-bit B load offsets

A 32-bit byte offset and uniform global base cut `v_lshl_add_u64`
instructions by about 14% versus the transposed-reads control in both
dense CPU replays. Total wave instructions fell 0.48% with device LTO
off and 0.96% with it on. The small aligned case issues 0.63% and 0.40%
more instructions respectively. The control and 32-bit-offset profile
match the same output and workspace references. Both can be included
in a matched dense GPU comparison. GPU timing is unmeasured.
[Transposed-reads control](gfx950-stream-k-row162-transpose.md)

## What LLVM generates

The control calculates the entire B address in 64-bit registers before
reading from global memory. The new profile gives LLVM the same
batch-adjusted pointer and computes the within-batch byte offset as
`2 * (k * strideB + column)` in i32. The guarded builder zero-extends
that offset for the byte-addressed GEP. LLVM's normal load lowering
uses an SGPR pair for the uniform base and one VGPR for the offset.

The first wide B load in the LTO-off assembly shows the difference.

```asm
; Control
v_lshl_add_u64 v[0:1], v[24:25], 1, v[0:1]
global_load_dwordx4 v[98:101], v[0:1], off

; Uniform global base and bounded byte offset
v_add_lshl_u32 v0, v22, v0, 1
global_load_dwordx4 v[98:101], v0, s[2:3]
```

The workgroup's existing LDS-broadcast ticket selects the batch. All
lanes use the same B base, which the builder expresses once with LLVM's
read-first-lane operation. The range guard checks that
`2 * ((K - 1) * strideB + N)` fits in unsigned 32 bits. Together with
the full-tile, K and alignment checks, that bounds every complete
16-byte load. Ineligible shapes continue through scalar staging.

A separate raw-buffer trial used the same B address but a four-word
scalar resource. LLVM issued over half a million extra lane restores
in each dense build. This ordinary global version uses two SGPRs for
the base and gets the same 64-bit arithmetic reduction with much less
spill and reload work. LLVM assigns registers and inserts waits for
both variants.

## Matched dense replay

The 2560 × 1024 × 4096 dispatch uses 256 workgroups. All images match
2,621,440 output elements, 10,485,760 FP32 partials and memory guards.
Every arm issues 1,310,720 MFMA operations, 786,432 128-bit memory
reads, 2,643,200 LDS instructions and 307,200 barriers.

| Metric | Control → 32-bit offset, LTO off | Control → 32-bit offset, LTO on |
|---|---:|---:|
| All wave instructions | 24,724,608 → 24,606,912 | 26,159,092 → 25,908,744 |
| `v_lshl_add_u64` | 2,019,328 → 1,733,632 | 2,056,224 → 1,778,720 |
| `v_readlane_b32` | 410,112 → 442,880 | 488,192 → 494,080 |
| Waits | 2,376,960 → 2,376,960 | 3,085,568 → 2,970,880 |
| Reported VGPRs including AGPRs | 410 → 408 | 400 → 399 |
| SGPR spill slots | 99 → 102 | 101 → 103 |
| LDS bytes | 26,372 → 26,372 | 26,372 → 26,372 |
| Private bytes and VGPR spills | 0 → 0 | 0 → 0 |

The raw-buffer trial issued 25,364,508 wave instructions with LTO off
and 26,701,300 with it on. The table compares the ordinary load
variant directly with the same transposed-reads control.

## Verification

Both device-LTO builds use ROCm 7.2.4 AMD LLVM 22. Each matches the
pinned writer's 216-byte launch packet and all 41 argument entries.
Assembly, object and linked image repeat byte for byte. Across both
builds, 68 existing assembly comparisons match exactly. The four
main fixtures check 75,177 outputs and 300,708 FP32 partials, including
a case that detects the order of summation. Active epilogue, zero-alpha
null A/B and seven invalid launches also pass.

Twenty-two additional traces with memory bounds and wait diagnostics
cover aligned, M/N edge, K-tail and independently misaligned operand
cases. Lowering the B extent limit to 4,096 elements in optimized IR
makes both builds take the scalar fallback on an otherwise eligible
input. The mutated images match the oracle and issue zero wide loads.
Removing the wait before the first B publication makes the simulator
flag its pending destination register.

The linked SHA-256 is
`72def514749aaf7f0d26723fc83f30fbde03ab5015814c344e5c70307b59bc88`
with LTO off and
`f15851767ffd6cac2a1e165fd9ddf3a25201bace21d3f9493a755762a9391e03`
with it on.
[Writer provenance](gfx950-stream-k-four-parts.md)

```bash
"$build/generator-llvm-ordinary" \
  --emit-config k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b \
  --target gfx950 --output "$out/row162-narrow-global-b.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Include this arm in the dense gfx950 comparison

Use the same pinned original, fragment-PHI and transpose images
from the [transpose recipe](gfx950-stream-k-row162-transpose.md#verify-and-time-the-same-three-images-on-gfx950).
Assemble and link the global-B variant above using the same SDK and
LTO setting. Then verify and time these four images together.

```bash
set -euo pipefail
"$out/k0-bench" --stream-k-row162-global-b verify "$original" "$original_symbol" "$fragment" "$transpose" "$global_b"
"$out/k0-bench" --stream-k-row162-global-b time "$original" "$original_symbol" "$fragment" "$transpose" "$global_b" 12 120 \
  | tee "$out/timing-global-b-$lto.partial.tsv"
mv "$out/timing-global-b-$lto.partial.tsv" "$out/timing-global-b-$lto.tsv"
sha256sum "$original" "$fragment" "$transpose" "$global_b" > "$out/images-global-b-$lto.sha256"
```

The runner verifies the edge and dense inputs before timing, then
checks the dense input again before printing samples. Compare
`global-b` and `transpose-b` within each round of
`row162_global_b_sample`. Repeat for both LTO builds.
