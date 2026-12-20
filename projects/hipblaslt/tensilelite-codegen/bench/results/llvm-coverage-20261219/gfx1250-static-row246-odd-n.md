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
