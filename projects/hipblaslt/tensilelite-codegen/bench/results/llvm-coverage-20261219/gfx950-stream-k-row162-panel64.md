# gfx950 Stream-K row 162 with a 64-element staging panel

Doubling the physical K panel reduced aligned barriers from 872 to 552
and issued instructions by 4.7–5.6% on the small aligned case. On the
exact GPU benchmark shape, the new images issued 22.6–22.7% fewer
instructions than the existing wide-load arm in bounds-checked rocJitsu
replay. The 64-element variant used substantially more vector registers.
On MI350X it used 3.32–5.71% less paired median GPU time than wide-only
LLVM and about 4.35× the pinned writer's GPU time. [MI350X results](#mi350x-device-results)

## What the measured gap contains

On MI350X, the existing combined wide-load and two-bank LLVM arm took
4.28× and 4.33× the pinned writer's GPU time with device LTO off and on.
Those results use AMD LLVM 23 and a dense 2560 × 1024 × 4096 problem.
The matched functional traces below use LLVM 22 and a 320 × 32 × 1280
aligned problem with eight workgroups. Both measurements have their own
correctness checks. [MI350X timing receipt](../k0-k1-gpu-shortlists-20261218/README.md#combined-profile-results-on-mi350x)

| Image | Wave instructions OFF / ON | 128-bit reads | LDS issues | Barriers |
|---|---:|---:|---:|---:|
| Pinned writer | 44,852 | 960 | 5,394 | 496 |
| Scalar LLVM | 150,792 / 154,456 | 0 | 11,960 | 872 |
| Wide loads, 32-element panel | 84,928 / 86,456 | 960 | 5,240 | 872 |
| Wide loads with two banks, 32-element panel | 84,152 / 84,360 | 960 | 5,240 | 584 |
| Wide loads, 64-element panel | 80,976 / 81,584 | 960 | 5,240 | 552 |

Each image issues 1,600 MFMA operations. The combined LLVM arm with LTO off
issues 27,792 more vector instructions, 8,656 more scalar instructions and
3,046 more control instructions than the writer. For example, vector moves
rise from 600 to 7,176 and accumulator writes from 1,280 to 3,136. The counts
show that matching wide load width leaves substantial work elsewhere.

## What a larger panel isolates

The pinned writer stages 128 K elements at a time. The LLVM variants issue
their 32-element panels more often. Each 32-element panel divides A into 640
eight-value groups and B into 128. With 256 workitems, the last A group and
B group run on half the workgroup. The 64-element panel divides A into
1,280 groups and B into 256, so each group covers a full workgroup. The
larger panel also does two MFMA steps between LDS publications. The existing
two-panel lookahead now spans 128 K elements instead of 64.

The named `wide128-panel64` arm reuses the current register loads, one-bank
LDS loop, and scalar fallback. Logical DepthU128 and the four-part queue,
fold order, launch packet and output epilogue stay the same. In the aligned
trace, execution-mask save sites execute 1,032 → 40 times with LTO off and
1,232 → 240 with LTO on versus wide-only. Barriers approach the writer's
count, while the total still exceeds 80,000 instructions.

| Resource | Wide 32 OFF / ON | Wide 64 OFF / ON |
|---|---:|---:|
| LDS bytes | 13,188 / 13,188 | 26,372 / 26,372 |
| VGPR metadata count | 276 / 272 | 434 / 422 |
| SGPR spill slots | 57 / 55 | 100 / 102 |
| Private scratch bytes | 0 / 0 | 0 / 0 |

The larger register queue uses VGPR lanes to hold spilled scalar values.
The trace also shows more lane reads and writes. A GPU run is needed to
compare the reduction in synchronization with the extra registers.

## Replay the GPU benchmark shape on the CPU

The same LTO-off images also pass the full 2560 × 1024 × 4096 launch with
256 workgroups, checking 2,621,440 D values, 10,485,760 FP32 partials and
all guards. Each image issues 1,310,720 MFMA operations. Counts are from
functional replay on this workload.

| Image | Wave instructions | 128-bit reads | Barriers | EXEC saves |
|---|---:|---:|---:|---:|
| Pinned writer | 17,494,928 | 786,432 | 202,752 | 0 |
| Scalar LLVM | 98,309,088 | 0 | 569,344 | 6,319,104 |
| Wide 32 | 42,958,816 | 786,432 | 569,344 | 797,696 |
| Wide 32 and two banks | 41,414,856 | 786,432 | 315,392 | 814,080 |
| Wide 64 | 33,249,820 | 786,432 | 307,200 | 10,240 |

The 64-element panel removes nearly all of the partial-group EXEC saves.
It leaves the wide memory-read count intact and reduces total issued
instructions by 22.6% versus the 32-element one-bank control on this shape.
The LTO-on traces corroborate the result. Wide, combined and 64-element
images issue 43,677,736, 42,306,012 and 33,777,800 instructions respectively,
and all three pass the same dense correctness checks.

On the LTO-off dense run, the 64-element image still issues 18.5 million
vector instructions versus 4.1 million for the pinned writer. That accounts
for 91% of the remaining instruction-count gap. Vector moves and transfers
to and from accumulator registers account for over 8.7 million of the extra
issues. The earlier combined-arm GPU receipt uses LLVM 23. The panel64
device run below uses LLVM 22 and measures the full kernel.

## Verification

Both LTO variants reproduce all 41 pinned launch argument records and the
216-byte packet. Assembly, object and linked image repeat byte for byte.
All 58 prior named assembly comparisons match byte for byte across both
LTO modes, including the four row 162 selections. The compact-LDS LTO-off
build also passes with 24,580 bytes of LDS. The full Stream-K suite passes in
both device-LTO builds. Both new
images match the pinned writer and independent reference on 75,177 output
values and 300,708 FP32 partials in four cases. Active epilogue, null A/B,
queue guards and seven invalid schedule checks pass.

The traced 22-case matrix checks full tiles, M and N edges, short final
panels, and independent A/B base and pitch misalignment. Both builds use
wide loads only on eligible tiles, and take scalar loads for a K length
that completes a 32-element panel but falls short of a 64-element panel.

```bash
"$build/generator-llvm-ordinary" --emit-config k0-160x32-sk5-split4-depth128-wide128-panel64 \
  --target gfx950 --output "$out/row162-panel64.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Compare four arms on gfx950

Use the [row 162 setup](../k0-k1-gpu-shortlists-20261218/README.md#verify-and-time-gfx950-stream-k-row-162)
to build the pinned original and the HIP runner. Build all LLVM arms
with one SDK. The runner checks batched edge and dense inputs before
timing and prints samples after the dense input passes again.
Both warmup and sample counts must be positive multiples of 12.

```bash
set -euo pipefail
for lto in OFF ON; do
  mkdir -p "$out/$lto"
  for variant in wide128 wide128-prefetch2 wide128-panel64; do
    base="$out/$lto/split4-$variant"
    "$out/build-$lto/generator-llvm-ordinary" --emit-config \
      "k0-160x32-sk5-split4-depth128-$variant" --target gfx950 --output "$base.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  images=("$original" "$original_symbol" "$out/$lto/split4-wide128.hsaco"
          "$out/$lto/split4-wide128-prefetch2.hsaco" "$out/$lto/split4-wide128-panel64.hsaco")
  "$out/k0-bench" --stream-k-row162-panel64 verify "${images[@]}" \
    | tee "$out/verify-panel64-$lto.tsv"
  "$out/k0-bench" --stream-k-row162-panel64 time "${images[@]}" 12 120 \
    | tee "$out/timing-panel64-$lto.partial.tsv"
  mv "$out/timing-panel64-$lto.partial.tsv" "$out/timing-panel64-$lto.tsv"
done
sha256sum "$original" "$out"/{OFF,ON}/split4-{wide128,wide128-prefetch2,wide128-panel64}.hsaco \
  > "$out/images-panel64.sha256"
```

The `row162_panel_sample` rows record round, position, part count,
arm and GPU microseconds. Compare within the same round and LTO build.

## MI350X device results

Alola job `67126506` used generator and runner source `dbcf70abd4e`.
AMD LLVM 22 `f58b06dce` and host Clang 20.1.2 built the LLVM images.
The Alola container built the HIP runner with GCC 13.3.1. The original
matched the pinned HSS row 162 hash. The four LLVM control images
matched the previous LLVM 22 receipts.

All four arms passed the batched edge and dense fixtures in both LTO
modes, including D, valid workspace partials, guards and restored counters.
The dense case passed again after timing. Each comparison used 120 paired
rounds after 12 warmups. The launch order matched the 12-round schedule.

| Device LTO | Comparison | Paired median GPU time change | Middle half of paired changes |
| --- | --- | ---: | ---: |
| Off | Panel64 vs. pinned writer | +337.46% | +330.04% to +345.31% |
| On | Panel64 vs. pinned writer | +334.57% | +327.70% to +341.67% |
| Off | Wide only vs. pinned writer | +364.62% | +356.96% to +372.72% |
| On | Wide only vs. pinned writer | +349.99% | +344.57% to +356.64% |
| Off | Combined vs. pinned writer | +341.16% | +334.58% to +347.05% |
| On | Combined vs. pinned writer | +344.78% | +338.49% to +351.19% |
| Off | Panel64 vs. wide only | −5.71% | −7.27% to −4.32% |
| On | Panel64 vs. wide only | −3.32% | −5.35% to −1.65% |
| Off | Panel64 vs. combined | −0.65% | −2.07% to +0.60% |
| On | Panel64 vs. combined | −2.01% | −3.89% to −0.59% |

Panel64 narrowed the gap to the existing writer slightly in this
allocation. Its comparison with the combined LLVM profile was small
and crossed zero with LTO off. Keep panel64 experimental. Raw samples,
assemblies and code-object hashes are in the private run archive.
