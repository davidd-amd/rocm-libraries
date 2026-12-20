# gfx942 HHS row 119 with an alpha/beta-only epilogue

Row 119 reuses row 327's 96×128 MFMA16 tile, DepthU64 loop and two
FP32 workspace planes. Its GEMM takes a 136-byte launch packet with 26
arguments. The original and LLVM metadata agree field for field. The
host-selected converter uses a 96-byte explicit argument packet in a
352-byte segment.

The original and both device LTO builds passed five bounds-checked
workloads through GEMM and conversion. Each image matched 223,368 FP32
workspace values, 111,684 FP16 output values and 8,298 padding slots.
Both deliberately shifted workspace addresses were detected. The replay
exercises the host's converter widths of 1, 2 and 4, and checks that GEMM
preserves D while conversion preserves the partials. The full-format
row 327 keeps its recorded assembly in both LTO builds. In the pinned
3,929-row gfx942 Equality sample, the narrow split selector now accepts
rows 119 and 327. Hardware correctness and timing are pending.

## Repeat

Use the `aquavanjaram_Cijk_Alik_Bljk_HHS_BH_UserArgs.yaml` Equality catalog
at ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Follow the
[row 327 toolchain and writer build](gfx942-k0-split-row327.md#repeat-the-comparison)
for solution 119. Its pinned converter symbols are
`Cijk_SH_PostGSU2_VW1`, `Cijk_SH_PostGSU2_VW2` and `Cijk_SH_PostGSU2_VW4`.
Use the same linked converter for the writer image and both LLVM builds.

```sh
for run in first repeat; do
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$out/$run.s" --solution-index 119 --narrow-split-workspace 2 \
    --launch-abi standalone-v3-136
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 \
    -filetype=obj "$out/$run.s" -o "$out/$run.o"
  "$llvm_bin/ld.lld" -shared --no-undefined "$out/$run.o" -o "$out/$run.hsaco"
done
for ext in s o hsaco; do cmp "$out/first.$ext" "$out/repeat.$ext"; done
for image in "$original" "$out/first.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2; exit}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    --gfx942-narrow-split-row119 "$converter"
done
```

[Artifact hashes](gfx942-k0-split-row119.tsv) · [Converter fields](gfx942-row119-converter-abi.tsv)
