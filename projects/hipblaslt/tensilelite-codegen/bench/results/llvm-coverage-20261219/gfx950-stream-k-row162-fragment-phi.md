# gfx950 row 162 with separate MFMA accumulator fragments

Keeping five four-value FP32 accumulator fragments separate across the
reduction loop reduced transfers between the vector and accumulator
register files by **92–93%** on the dense row 162 workload in functional
rocJitsu. Wave instructions fell **15.8% with device LTO off** and **12.4%
with it on**, compared with the 64-element panel control. Both images
produce the same output and partial sums as the pinned writer. Device
LTO on still issues more waits. GPU runtime and occupancy are unmeasured
for this experiment.
[64-element panel control](gfx950-stream-k-row162-panel64.md)

## What changed in the generated code

The control carries all 20 FP32 results through one vector PHI at the
loop header and one at the branch that joins the optional second MFMA
step. The new profile uses five four-value PHIs at each join. That
matches the shape produced by each MFMA. The reduction still returns 20
FP32 values in the existing order to the same Stream-K workspace and
output code.

For example, the optimized LLVM IR at the wide-load loop header
contains these PHIs with device LTO off. The second excerpt shows the
first of the five fragment PHIs.

```llvm
; 64-element panel control
%lds.accumulator = phi <20 x float> [ zeroinitializer, %lds.prefetch.ready.wide ], [ %836, %lds.publish.wide ]

; Separate accumulator fragments
%lds.accumulator.fragment = phi <4 x float> [ zeroinitializer, %lds.prefetch.ready.wide ], [ %lds.completed.fragment, %lds.publish.wide ]
```

The control assembly reads `a0`–`a19` to VGPRs at the wide-loop header.
For the first fragment, it reads `a0` to `v246`, then writes `v246`
back to `a0` before the next MFMA. The changed assembly keeps the
accumulator for that MFMA in `a[0:3]` through the loop. The linked
images still contain 20 static `v_mfma_f32_16x16x32_f16` instructions
across their wide and scalar paths. Some accumulator-register moves
remain at other points in the kernel.

| Metric | Panel 64, LTO off | Fragment PHIs, LTO off | Panel 64, LTO on | Fragment PHIs, LTO on |
|---|---:|---:|---:|---:|
| Wave instructions | 33,249,820 | 27,991,108 | 33,777,800 | 29,598,708 |
| AGPR-to-VGPR reads | 2,947,328 | 264,192 | 2,912,320 | 196,608 |
| VGPR-to-AGPR writes | 3,026,944 | 220,160 | 3,010,560 | 195,584 |
| AGPR-to-AGPR moves | 0 | 188,416 | 0 | 188,416 |
| Ordinary `v_mov_b32_e32` moves | 3,629,056 | 3,663,872 | 3,641,600 | 3,627,264 |
| `s_waitcnt` | 2,912,512 | 2,902,272 | 2,772,224 | 3,478,784 |
| Reported VGPR count including AGPRs | 434 | 418 | 422 | 403 |
| AGPR count | 178 | 162 | 166 | 147 |
| SGPR spill slots | 100 | 100 | 102 | 102 |

All four dense runs issue 1,310,720 MFMA operations, 786,432 128-bit
global reads, 4,216,064 LDS operations and 307,200 barriers. All links
allocate 26,372 LDS bytes, report an accumulator offset of 256 and
have zero private scratch and VGPR spill slots. The register count
difference is in AGPRs. The pinned writer issues 17,494,928 wave
instructions on the same CPU replay, so a substantial instruction
count gap remains.

## Verification

The dense case uses the GPU benchmark's 2560 × 1024 × 4096 geometry
and 256 workgroups. The CPU replay checks 2,621,440 output values,
10,485,760 FP32 partials and bounds guards per arm. An independent
320 × 32 × 1280 case reduces total wave issues from 80,976 to 74,352
with LTO off and from 81,584 to 75,432 with it on.

Both builds match all 41 original launch argument fields in the
216-byte packet. The four core fixtures compare 75,177 output values
and 300,708 workspace partials, including a case that distinguishes
the FP32 fold order. Active epilogue, null A/B with zero alpha, queue
guards and seven rejected launches pass. The supplemental 22 replay
checks cover M and N edges, short final panels and independent A/B
pitch and pointer misalignment. Assembly, object and linked code
repeat byte for byte for each build. Across both LTO builds, 64
previously accepted assembly outputs remain byte identical, including
the 64-element control. The candidate is a named opt-in for gfx950.

The pinned writer code object SHA-256 is
`9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae`.
The ROCm 7.2.4 AMD LLVM 22 candidate image hashes are
`3d50a05e0c4397cba9240f327c2f1d4dc211ab549a1ebdeb601356b45d714b13`
with device LTO off and
`3e7709d21b06a1db80991a3ba1e1c3a1e89e1b3e35419b005557679198f5e2e2`
with it on.
[Writer provenance](gfx950-stream-k-four-parts.md)

```bash
"$build/generator-llvm-ordinary" \
  --emit-config k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi \
  --target gfx950 --output "$out/row162-panel64-fragment-phi.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Compare five arms on gfx950

Prepare the original, wide, combined and panel64 images using the
[panel64 recipe](gfx950-stream-k-row162-panel64.md#compare-four-arms-on-gfx950).
Add the fragment-PHI image using the same SDK and LTO build. The
runner checks all five images on the edge and dense cases, times
the dense case, then checks it again before emitting samples.

```bash
set -euo pipefail
for lto in OFF ON; do
  variant=wide128-panel64-fragment-phi
  base="$out/$lto/split4-$variant"
  "$out/build-$lto/generator-llvm-ordinary" --emit-config \
    "k0-160x32-sk5-split4-depth128-$variant" --target gfx950 --output "$base.s"
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  images=("$original" "$original_symbol" "$out/$lto/split4-wide128.hsaco"
          "$out/$lto/split4-wide128-prefetch2.hsaco" "$out/$lto/split4-wide128-panel64.hsaco"
          "$base.hsaco")
  "$out/k0-bench" --stream-k-row162-fragment-phi verify "${images[@]}" \
    | tee "$out/verify-fragment-phi-$lto.tsv"
  "$out/k0-bench" --stream-k-row162-fragment-phi time "${images[@]}" 20 120 \
    | tee "$out/timing-fragment-phi-$lto.partial.tsv"
  mv "$out/timing-fragment-phi-$lto.partial.tsv" "$out/timing-fragment-phi-$lto.tsv"
done
sha256sum "$original" "$out"/{OFF,ON}/split4-{wide128,wide128-prefetch2,wide128-panel64,wide128-panel64-fragment-phi}.hsaco \
  > "$out/images-fragment-phi.sha256"
```

One 20-round cycle balances launch position and predecessor. Compare
`fragment-phi` with `panel64` within each round to isolate the
accumulator change. The two LTO modes have separate timing files.
