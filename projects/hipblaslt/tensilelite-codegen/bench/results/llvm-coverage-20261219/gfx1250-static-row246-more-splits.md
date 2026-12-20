# gfx1250 row 246 with longer reductions and four tiles

The same StaticGrid, WMMA and dense workspace builders handle four
more named launches. Both LTO modes match the original on every FP32
partial and final FP16 D value. [Pinned eight-part reference](gfx1250-static-row246-parallel.md)

| Shape, one batch | Workgroups | Parts per tile | FP32 partials | FP16 D values | Converter |
| --- | ---: | ---: | ---: | ---: | --- |
| M32 N32 K6144 | 12 | 12 | 12,288 | 1,024 | PostGSU16 VW1 |
| M32 N32 K8192 | 16 | 16 | 16,384 | 1,024 | PostGSU16 VW1 |
| M64 N64 K4096 | 32 | 8 | 32,768 | 4,096 | PostGSU8 VW4 |
| M96 N32 K4096 | 24 | 8 | 24,576 | 3,072 | PostGSU8 VW4 |

Both long-K requests generate byte-identical converter assembly. The
12-plane launch reads its 12 planes, and the 16-plane launch reads
four more. At signed-zero alpha the main clears plane zero and
leaves the other planes intact. A and B stay unmapped, and conversion
produces beta-only D.

For the four-tile case, rank selects `tile = rank / 8` and
`split = rank % 8`. Workspace index is
`split * 4096 + column * 64 + row`. The pinned host picks grid 32
at 131,072 available workspace bytes and grid four below that
threshold. Four diagnostic launch prefixes confirm the first rank
of each tile. An independent VW4 check verifies padded C/D, ordered
cancellation, active and negative-zero beta, and bad packets.

M96 N32 reuses the same implementation with three tile rows and
one tile column. The pinned host picks grid 24 at 98,304 workspace
bytes and grid three below the threshold. Workspace uses
`split * 3072 + column * 96 + row`, and VW4 uses three groups.
Three diagnostic rank prefixes and signed-zero alpha pass.

```sh
for name in k0-32x32-wmma32-static-parallel12-kk \
            k0-32x32-wmma32-static-parallel16-kk \
            k0-64x64-wmma32-static-parallel-kk \
            k0-96x32-wmma32-static-parallel-kk; do
  "$build/generator-llvm-ordinary" --emit-config "$name" --target gfx1250 --output "$out/$name.s"
  "$build/generator-llvm-ordinary" --emit-converter "$name" --target gfx1250 --output "$out/$name-converter.s"
done
ctest --test-dir "$build" --output-on-failure --no-tests=error \
  -R '^llvm-k0-gfx1250-static-parallel'
```

Run both LTO builds. These named launches have CPU functional
evidence. GPU timing is pending.
