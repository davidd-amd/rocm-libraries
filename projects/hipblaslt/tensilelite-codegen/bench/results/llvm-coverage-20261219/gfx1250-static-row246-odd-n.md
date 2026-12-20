# gfx1250 row 246 with a partial second N tile

Both LTO builds match the original on 16,128 FP32 workspace values
and 2,016 FP16 outputs at M32, N63, K4096 and batch 1. The launch
uses eight splits per tile and sixteen workgroups. The second tile
has 31 valid columns. PostGSU8 VW1 converts the 2,016 outputs.

The pinned host selects this parallel launch at 65,536 workspace
bytes. That capacity reserves sixteen full tile allocations. The
dense planes occupy 64,512 bytes, with element offset
`split * 2016 + column * 32 + row`. At 65,535 bytes the host
chooses a two-group tree launch.

The same StaticGrid and WMMA builders use the exact logical extent.
Checks cover signed-zero alpha with null A and B, diagnostic rank
prefixes, and rejection of a consistent but incorrect N64 packet.
Ten previous main and converter assemblies match byte for byte in
each build. [Device commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)

```sh
"$build/generator-llvm-ordinary" --emit-config k0-32x63-wmma32-static-parallel-kk \
  --target gfx1250 --output "$out/row246-32x63.s"
"$build/generator-llvm-ordinary" --emit-converter k0-32x63-wmma32-static-parallel-kk \
  --target gfx1250 --output "$out/row246-32x63-converter.s"
ctest --test-dir "$build" --output-on-failure --no-tests=error -R '^llvm-k0-gfx1250-static-parallel63'
```

Device timing is pending.

## Partial tiles on both axes

M63 N33 K4096 uses the same two-by-two tile schedule as M64 N64.
The pinned host chooses grid 32 at 131,072 workspace bytes and
grid four below that threshold. The eight dense planes hold
16,632 FP32 values in 66,528 bytes. Odd M selects scalar VW1 for
all 2,079 D values. The final row and column tiles have 31 and one
valid elements along their partial axes.

Both LTO builds match the pinned original on the main and converter
argument records, all workspace values, D and guards. Four raw rank
prefixes verify tile order. Signed-zero alpha, invalid launch and
converter strides, and padded C/D check the shared contract.
All six earlier main/converter pairs retain their bytes.
[Device commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)
