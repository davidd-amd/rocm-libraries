# gfx950 Stream-K row 162 A fragment alignment

The 32-byte A-row pad gives every lane a 16-byte-aligned A fragment.
LLVM lowers it to `ds_read_b128`. On the matched small aligned case,
the new layout cuts **modeled LDS cycles by 27.5%**, and per-workgroup
LDS rises from 26,372 to 30,212 bytes. Dense issued
instructions change by −0.12% with device LTO off and +0.40% with it
on. This is an opt-in for comparing the modeled LDS benefit with the
extra LDS allocation on a device.
GPU timing is unmeasured. [32-bit B offset control](gfx950-stream-k-row162-narrow-global-b.md)

## The lane addresses determine the load form

A physical panel holds 160 rows and 64 K values. For a wave64 lane
`l` and a 16-row matrix fragment, the read begins at
`row * (128 + A_padding) + 2 * (inner_K + 8 * (l / 16))` bytes from
the A LDS base. Here `inner_K` is 0 or 32. All eight half values stay
inside their row. A compile-time check enumerates all 2,560 reads.
The K offset is a multiple of 16 bytes, so the row
stride determines the alignment. With the existing eight-byte pad,
both wave row parities occur and half the reads start at 8 modulo 16.

The shared reader already emits one `<8 x half>` load. Changing the
row padding to zero or 32 raises its proven LLVM alignment from 8 to
16. The following representative LDS instructions feed the same
MFMA operand.

```asm
; Eight-byte row padding
ds_read2_b64 v[124:127], v30 offset1:1

; Thirty-two-byte row padding
ds_read_b128 v[28:31], v0
```

Each form issues one instruction per A fragment. The aligned form
changes how the LDS services the read. The shared layout also changes
the destination for A staging stores. The app supplies the new pad
through `lds_a_padding_bytes`, and the existing reader and publisher
use the resulting offsets. B retains the transposed read and its
32-byte padding. The change in B's starting address is a multiple of
the bank model's 256-byte read period.

## Matched results

The dense 2560 × 1024 × 4096 case uses 256 workgroups. Each replay
checks 2,621,440 output elements, 10,485,760 FP32 partials and guards.
All variants issue 1,310,720 A LDS reads, 1,310,720 MFMA operations,
786,432 128-bit global reads and 307,200 barriers. The original writer
also issues 1,310,720 `ds_read_b128` operations on this fixture.

| A-row padding | Dense wave instructions OFF / ON | Dense waits OFF / ON | Dense `v_mov_b32_e32` OFF / ON |
|---|---:|---:|---:|
| 8 bytes, control | 24,606,912 / 25,908,744 | 2,376,960 / 2,970,880 | 3,298,304 / 3,319,040 |
| 0 bytes | 24,355,876 / 26,789,292 | 2,368,768 / 2,972,928 | 3,296,256 / 3,324,160 |
| 32 bytes | 24,577,228 / 26,012,236 | 2,368,768 / 3,097,856 | 3,300,352 / 3,333,376 |

On the small aligned case with M320, N32 and K1280, rocJitsu reports
3,320 LDS instructions in all three arms. Its LDS bank model reports
the following costs. The two LTO builds agree for each layout.

| A-row padding | Modeled LDS cycles | Modeled extra cycles | LDS allocation |
|---|---:|---:|---:|
| 8 bytes, control | 23,256 | 1,280 | 26,372 B |
| 0 bytes | 36,056 | 20,480 | 25,092 B |
| 32 bytes | 16,856 | 1,280 | 30,212 B |

Padding by 32 bytes retains the same modeled conflicts as the
control. The 1,280 excess cycles match the 640 B
transpose reads at two modeled excess cycles each. It also drops modeled LDS cycles from
12,120 to 9,720 on the one-value K tail and from 21,864 to 16,744
on the N-edge case. The compact layout reduces allocated LDS but
introduces modeled A bank conflicts. Across 22 small holdouts,
the 32-byte-layout wave counts differ by at most 0.23%.

The dense traces still issue about 3.3 million ordinary vector moves
in every arm. The control's A read already writes directly to the
four VGPRs used by MFMA. Widening the instruction does not remove
that broader move count. The 32-byte pad keeps the control's
408/399 reported vector-plus-accumulator registers and 102/103
scalar spill slots. The compact build reports 408/349, with its
LTO-on AGPR count falling from 143 to 93. All builds report zero
private scratch and zero VGPR spill slots.

## Verification

Both profiles preserve the 216-byte packet and all 41 pinned
argument fields. The four main fixtures check 75,177 output
values and 300,708 FP32 partials, including the ordered fold.
Active epilogue, null A/B with zero alpha, and seven invalid
launches pass. The 22 additional traces per profile exercise
aligned, edge, K-tail and independently misaligned operand cases.
Each trace uses memory bounds and memory-wait checking. The
fallback writes values or zeros into the same aligned LDS layout
before the matrix read.

Assembly, object and linked code repeat byte for byte in both
device-LTO builds. The 70 earlier assembly comparisons also match.
The toolchain is ROCm 7.2.4 AMD LLVM 22 with host Clang 20.
The reusable numeric padding field produces the same assembly, object
and linked image as the measured 32-byte prototype in both modes.
The final named profile passes the assembly, descriptor and CPU replay
checks in both builds.
[Writer provenance](gfx950-stream-k-four-parts.md)

```bash
"$build/generator-llvm-ordinary" \
  --emit-config k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32 \
  --target gfx950 --output "$out/row162-pad-a32.s"
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```

## Compare both A layouts on gfx950

Use the original image and the 32-bit global B control prepared in
the [global B recipe](gfx950-stream-k-row162-narrow-global-b.md#include-this-arm-in-the-dense-gfx950-comparison).
The assembly above gives the corresponding A32 image. Assemble it
with the same ROCm SDK and repeat the comparison for each LTO build.
The runner checks the full four-plane workspace and D for both shapes
before timing, then checks the dense case again before printing samples.

```bash
set -euo pipefail
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
  "$out/row162-pad-a32.s" -o "$out/row162-pad-a32.o"
pad_a32="$out/row162-pad-a32.hsaco"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$out/row162-pad-a32.o" -o "$pad_a32"
"$out/k0-bench" --stream-k-row162-pad-a32 verify "$original" "$original_symbol" "$global_b" "$pad_a32"
"$out/k0-bench" --stream-k-row162-pad-a32 time "$original" "$original_symbol" "$global_b" "$pad_a32" 12 120 \
  | tee "$out/timing-pad-a32-$lto.partial.tsv"
mv "$out/timing-pad-a32-$lto.partial.tsv" "$out/timing-pad-a32-$lto.tsv"
sha256sum "$original" "$global_b" "$pad_a32" > "$out/images-pad-a32-$lto.sha256"
```

Compare `pad-a32` with `global-b` within each round of
`row162_pad_a_sample`. The original gives a second reference time.
