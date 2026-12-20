# Combine 128-bit operand loads and quad workspace on gfx950

Row 165 can use the existing 128-bit operand loader with quad-permute FP32
workspace. In aligned CPU replay, the new selection replaces 2,560 executed
16-bit reads with 320 128-bit reads in each LTO build. A K tail and an
unaligned A pointer take the scalar operand path. Both paths pass the original
row's output and workspace checks. Device performance remains open.

## What the configuration changes

The named `k0-128x32-sk5-split4-depth128-hhs-wide128-workspace-quad` profile
adds `operand_copy = register_128` to the existing row 165 quad workspace
profile. The launch uses DepthU128 and the reduction stages 32 K elements
at a time. The shared loader selects wide A and B reads for complete M/N tiles,
K divisible by 32, and 16-byte-aligned operand addresses and strides. It runs
the scalar reduction when those conditions fail. Both reduction paths feed the
same quad-permute workspace publish and fold.

| Static metric | Quad OFF | Compound OFF | Quad ON | Compound ON |
|---|---:|---:|---:|---:|
| 128-bit loads / stores | 64 / 16 | 73 / 16 | 64 / 16 | 73 / 16 |
| Quad-permute moves | 304 | 304 | 304 | 304 |
| Wait sites | 96 | 113 | 98 | 126 |
| Workgroup barriers | 8 | 10 | 8 | 10 |
| VGPRs | 204 | 216 | 196 | 200 |

The compiled image includes both staging paths. The functional trace keeps the
same executed MFMA count, workgroup barrier count and wide workspace store count
for each case. LDS use is 11,012 bytes with zero private scratch in all four
images. The cache writebacks, invalidations and wrapping atomics remain at two
each.

| Verified CPU fixture | Executed 128-bit reads, quad → compound | Executed 16-bit reads, quad → compound |
|---|---:|---:|
| Aligned M256 N32 K512 | 384 → 704 | 2,688 → 128 |
| Batched edge M257 N35 K513 with workspace four bytes past 16-byte alignment | 2,304 → 2,304 | 12,332 → 12,332 |
| M256 N32 K512 with A two bytes past 16-byte alignment | 384 → 384 | 2,688 → 2,688 |

The 16-bit counts include narrow epilogue reads. Timing on gfx950 is needed to
compare the extra registers and wait instructions with the change in load width.

## Evidence and device verification

Both LTO builds reproduce all 41 pinned writer argument records and the
216-byte kernarg packet. Assembly, relocatable object and linked code object
repeat byte for byte. Previous row 165 scalar, DS-vector and quad images and
the row 162 staging experiments compare byte for byte.

Bounds-checked CPU tests cover the native row 165 aligned and offset fixtures,
which check 26,182 FP16 D cells and 104,728 valid FP32 partials per LTO mode.
They also check ordered and uneven folds, malformed schedules, both bias data
types, null A/B, active beta, scale, ReLU, counters and guards. The shifted-A
case checks the shared loader's scalar fallback against the same CPU oracle.

| Device LTO | Compound linked SHA-256 |
|---|---|
| OFF | `da98debc0ca98af758a2bae0db9216eb8771f53408ae649fe7751dc54328318a` |
| ON | `c913331d0befd57b6f2616ec5655765833c053f9691a3955899c505325a8f407` |

## Compare five code objects on gfx950

Build the pinned writer and three LLVM controls using the
[row 165 device handoff](gfx950-stream-k-hhs-workspace-device.md) and
[quad-permute runbook](gfx950-stream-k-hhs-workspace-quad.md). Compile the HIP
runner with this campaign's source and link the compound image. Verify all
five code objects in one invocation for each LTO configuration.

```bash
for lto in OFF ON; do
  base="$out/$lto/row165-wide128-quad"
  "$out/build-$lto/generator-llvm-ordinary" --emit-config \
    k0-128x32-sk5-split4-depth128-hhs-wide128-workspace-quad --target gfx950 --output "$base.s"
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  "$out/k0-bench" --stream-k-row165-workspace-compound verify "$original" "$original_symbol" \
    "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco" \
    "$out/$lto/row165-quad.hsaco" "$base.hsaco"
done
```

Expect five `stream_k_catalog_verified` records per fixture and actual workspace
address residues 0 and 4 modulo 16. The runner checks the same launch packet,
FP16 output, FP32 partials, counters, and guards for all five images.

Run timing after device verification passes. The timing action checks all five
images on both alignments again, samples the aligned fixture, then rechecks
its output and partials. Warmups and sample rounds are positive multiples of
20. Each cycle gives each image four visits per position and five visits after
each other image, including across round boundaries.

```bash
lto=OFF
"$out/k0-bench" --stream-k-row165-workspace-compound time "$original" "$original_symbol" \
  "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco" \
  "$out/$lto/row165-quad.hsaco" "$out/$lto/row165-wide128-quad.hsaco" 20 60
```

This produces 60 `row165_workspace_sample` records per image, timed with HIP
events. The compound arm is labeled `wide128-quad-workspace`.
