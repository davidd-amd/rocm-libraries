# gfx950 BSS Stream-K row 175

The LLVM generator reuses the 64×32 HSS two-value workspace layout and
the BF16 input types from BSS row 162. Origami row 175 uses DepthU128,
four-part Stream-K and FP32 C and D. Its packed FP32 partials use the
existing lane mapping and ordered fold. The generated instructions
access each component with a single dword load or store. This is a
correctness result. Physical GPU correctness and timing remain pending.

The pinned writer and both LLVM device-LTO builds match 75,177 FP32
outputs across four cancellation, batching and edge cases. A separate
case checks 6,755 outputs and encodes row, column and part in every
workspace value. Its coordinates are exactly representable in BF16.
The cases check FP32 partials, D padding and all workspace guards and
queue flags. The epilogue check covers active beta, scale, FP32 bias,
ReLU and null operands at zero alpha. Seven malformed schedules leave
the output, workspace and flags intact.

| Linked image | SHA-256 |
| --- | --- |
| Pinned TensileLite writer | `a3f3e555e70e50733a776f3ec002da6418fc72f1845312d4f25087de8aa2c833` |
| LLVM, device LTO off | `416271b6aa8d7bd336dbc2c6e946f0419eaf67ed974519acf4bf7c7af09d857b` |
| LLVM, device LTO on | `3b7c8a8491cf9b24d053baa3d1867e6b1e9f35f282e84c2c3d1c417d17d759b6` |

Both generated code objects preserve all 41 native launch argument
metadata records in the 216-byte packet. They repeat byte for byte
within their LTO configuration and use 6,660 bytes of LDS with zero
scratch. All 22 earlier Stream-K profiles produced identical assembly
in each LTO mode, for 44 byte-for-byte holdout comparisons.

Use the same pinned Origami BSS T/T catalog as
[BSS row 162](gfx950-stream-k-bss-row162.md), at ROCm Libraries commit
`507324fffa540b53e9e2d4da45ddce57742c5417`. Its catalog SHA-256 is
`91e18f4e69f679b254a9d3f01fffbad439a70aa2715625bee79f2ac749877a6b`.
Select row 175 with UID `0uR2gHovgmg0`. Only rows 162 and 175 from
this BSS catalog are admitted for four-part Stream-K.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row175-bss.s" --solution-index 175 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
