# gfx950 row 162 with transposing LDS reads for B

The transposing-read profile replaces eight scalar LDS reads of B with
two `ds_read_b64_tr_b16` instructions per MFMA fragment. On a matched
aligned CPU replay, LDS instructions fall from 5,240 to 3,320 with either
device LTO setting. The simulator's LDS model reports 1,280 extra
bank-conflict cycles where the control has zero. Both images match the
pinned writer's output and workspace. GPU runtime remains open.
[Fragment-PHI control](gfx950-stream-k-row162-fragment-phi.md)

## What the profile changes

The profile adds the existing `transpose_lds_b` option to the
64-element, separate-accumulator Stream-K build. The loader writes B to
LDS in the existing layout with 32 consecutive columns per K element.
In each 16-lane group, a lane reads four adjacent FP16 columns from one of
four successive K rows. The instruction assembles these reads so each
destination lane gets four K values for its column. Two instructions
supply the eight FP16 B values needed by MFMA.

For row 162, each eight-byte source group is aligned and stays inside
its LDS row. The groups also fit within each 256-byte padding interval.
The normal and compact padding maps both reproduce all 2,048 B values in
the 64 × 32 panel. The named request is allowed only with its matching
transpose setting. The guard on more than four fragments per axis
continues rejecting unrelated transpose, XOR and custom-padding
combinations. Edges and K tails use the existing scalar writes and
zero-fill. The read cooperates across lanes after those writes.

The linked code still contains 20 static FP32 MFMA operations across the
wide and scalar paths. The 128-bit global loads, LDS allocation and
workspace format stay the same. The new instruction paths use the
existing B-load intrinsic and introduce no separate GEMM algorithm.
[Earlier gfx950 LDS transpose experiment](../gfx950-k0-lds-transpose-20261217/README.md)

## Matched instruction counts

These are verified CPU replays of actual issued instructions. The
320 × 32 × 1280 case uses eight workgroups. The K-tail case exercises
scalar staging with one value in the final panel.

| Case | Device LTO | Wave instructions, control → transpose | LDS reads of one half | Transposing LDS reads | B packing permutes |
|---|---|---:|---:|---:|---:|
| Aligned | Off | 74,352 → 70,320 | 2,560 → 0 | 0 → 640 | 1,280 → 0 |
| Aligned | On | 75,432 → 71,136 | 2,560 → 0 | 0 → 640 | 1,280 → 0 |
| K tail | Off | 97,662 → 95,078 | 960 → 0 | 0 → 240 | 480 → 0 |
| K tail | On | 100,254 → 98,198 | 960 → 0 | 0 → 240 | 480 → 0 |

The dense 2560 × 1024 × 4096 benchmark geometry uses 256 workgroups.
Each image matches 2,621,440 output values, 10,485,760 FP32 partials and
all guards in functional replay. Across both LTO settings, issued wave
instructions fall about 12% and LDS instructions fall 37%.

| Dense metric | LTO off, control → transpose | LTO on, control → transpose |
|---|---:|---:|
| Wave instructions | 27,991,108 → 24,724,608 | 29,598,708 → 26,159,092 |
| LDS instructions | 4,216,064 → 2,643,200 | 4,216,064 → 2,643,200 |
| LDS reads of one half | 2,097,152 → 0 | 2,097,152 → 0 |
| Transposing LDS reads | 0 → 524,288 | 0 → 524,288 |
| B packing permutes | 1,048,576 → 0 | 1,048,576 → 0 |
| Waits | 2,902,272 → 2,376,960 | 3,478,784 → 3,085,568 |

Every dense run issues 1,310,720 MFMA operations, 786,432 128-bit
global loads and 307,200 barriers.

## Code object resources and verification

| Resource | LTO off, control → transpose | LTO on, control → transpose |
|---|---:|---:|
| LDS bytes | 26,372 → 26,372 | 26,372 → 26,372 |
| Reported VGPR count including AGPRs | 418 → 410 | 403 → 400 |
| AGPR count | 162 → 154 | 147 → 144 |
| SGPR spill slots | 100 → 99 | 102 → 101 |
| Private scratch and VGPR spill slots | 0 → 0 | 0 → 0 |

Both LTO builds match all 41 original launch argument fields and the
216-byte packet. The tests compare 75,177 output values and 300,708
FP32 partials across the four main fixtures. They also cover the
ordered fold, seven invalid launches, active epilogue and null A/B for
zero alpha. Twenty-two additional dispatches cover full, edge,
misaligned and short-tail cases. Shifting the B read's LDS base by
eight bytes triggers a first-output mismatch on the aligned fixture.
Assembly, object and linked image repeat byte for byte. The 66 prior
assembly comparisons are also byte identical across both LTO builds.

The pinned writer image is
`9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae`.
The ROCm 7.2.4 AMD LLVM 22 transpose image is
`23f6dc220df93c0e757801fd68d2e08ce1a355b24a72d8283a4b671c4dbdc51a`
with device LTO off and
`cc403e591093a1dafdbcd7acddb5fb781db213df7c15ff5f45fc37d72552afd4`
with it on.
[Writer provenance](gfx950-stream-k-four-parts.md)

```bash
"$build/generator-llvm-ordinary" \
  --emit-config k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose \
  --target gfx950 --output "$out/row162-panel64-fragment-phi-transpose.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Verify and time the same three images on gfx950

Use the [fragment-PHI recipe](gfx950-stream-k-row162-fragment-phi.md#compare-five-arms-on-gfx950)
for the original and fragment images. Assemble and link the
transpose variant above with the same compiler and LTO setting.
Set `fragment` and `transpose` to those linked images.

```bash
set -euo pipefail
"$out/k0-bench" --stream-k-row162-transpose-b verify "$original" "$original_symbol" "$fragment" "$transpose"
"$out/k0-bench" --stream-k-row162-transpose-b time "$original" "$original_symbol" "$fragment" "$transpose" 12 120 \
  | tee "$out/timing-transpose-b-$lto.partial.tsv"
mv "$out/timing-transpose-b-$lto.partial.tsv" "$out/timing-transpose-b-$lto.tsv"
sha256sum "$original" "$fragment" "$transpose" > "$out/images-transpose-b-$lto.sha256"
```

The runner verifies output and workspace before and after timing.
Repeat with each LTO build. Compare the `row162_transpose_sample`
records within the same round and LTO mode.
