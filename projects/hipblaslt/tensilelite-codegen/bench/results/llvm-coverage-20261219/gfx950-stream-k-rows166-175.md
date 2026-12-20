# gfx950 four-part Stream-K catalog rows 166 and 175

Both gfx950 Origami rows now use the shared four-part Stream-K traversal,
queue, FP32 workspace and ordered fold. Row 166 packs four adjacent M
elements per workspace group. Row 175 packs two. A typed workspace setting
changes the slot address used by both publication and fold. Existing
scalar layouts retain their address calculation. Operand staging, memory
operation widths and scheduling stay as in the current LLVM builder.
Hardware correctness and timing for these two profiles remain unmeasured.

| Source row | Tile and DepthU | Workspace group | LLVM LDS | LLVM private scratch | Pinned native HSACO SHA-256 |
| --- | --- | ---: | ---: | ---: | --- |
| 166 | 128×32, 128 | 4 | 11,012 B | 0 B | `b90ba1ed9db127b2e41c6829d8c5b8215805deb4c577fd719863998de29b0487` |
| 175 | 64×32, 128 | 2 | 6,660 B | 0 B | `cfb3a910785ffe4a4bf2e43be550b290afa4f0bace4022aa4f04e2b83210100e` |

The source is the [HSS T/T Origami catalog also used for rows 31 and 111](README.md#catalog-selection-for-gfx950-stream-k)
at commit `507324fffa540b53e9e2d4da45ddce57742c5417`, SHA-256
`63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d`.
The enabled selection is limited to row 166 with UID `0uR2gHqlOZJ0`
and row 175 with UID `0uR2gHqmFjLY`, both with the explicit four-part
schedule. It checks the gfx950 v3 queue and launch declaration, existing
HSS T/T epilogue and traversal settings, the source output widths, and
the exact workgroup and MFMA geometry. Inspection shows the two new
`workspace_vector_width` values. The full examined catalog admits
166, 170, 175 and 181 in this mode.

The normal output path assigns a logical row and column to each MFMA
accumulator. For these two shapes, `W` is the workspace group width, and `r` and
`c` are the tile-local output coordinates. Adjacent M values
`r % W` occupy adjacent slots. The native vector row is `r / W`;
its quotient and remainder by 16 select the native M wave and lane
within a 16-lane group. The N wave comes from `c / 16`, and the
N lane group comes from `(c % 16) / 4`. The resulting slot is
`W * ((c % 4) * 256 + native_serial) + r % W`. Both workspace
writes and ordered fold loads use this address. The slot decoder in the
simulator test starts from the workspace slot instead.

Native and LLVM images passed workspace and final D comparisons across
four standard launch cases and two positive epilogue cases, and the
epilogue removal witness detected a missing activation. A separate
marker workload uses one unique exact FP32 value for every valid
`(batch, row, column, part)` coordinate. The native and LLVM CPU replays
each check 13,510 output cells and 54,040 valid workspace slots. The
guard checks detect writes before or after the workspace allocation.
Workspace slots for coordinates outside M or N are padding. The
original wrote 40,144 nonzero padding slots in this workload, where
the contract leaves the contents unspecified. Reading the same capture with the scalar layout fails
at slot 16 on both rows.

In each device LTO mode, the linked ELF preserves all 41 ordered v3
argument records, a 216-byte packet, workgroup size 256, wave64, and
kernarg preload of 11 words at byte 0. As in the previous Stream-K
profiles, the writer puts only the metadata size at 216. LLVM puts 216
in both the metadata and the separate descriptor size field. Two YAML invocations and the
typed named invocation produce identical assembly, relocatable ELF, and
linked ELF. The linked hashes were recorded separately because device
LTO may change the generated kernel. Both modes detect seven malformed
launch packet fixtures for each new row. The 34 earlier named assembly
snapshots match, including the row 162 staging variants and rows
170/181. All four targeted CTest runs passed. ROCm 7.2.4 provided the AMDGPU
assembler and linker.

| Row | Linked SHA-256, device LTO off | Linked SHA-256, device LTO on |
| --- | --- | --- |
| 166 | `6b3f09bf4d40decc4860922fbfd5250d2feea3d7c292c078e7a5aa40b185fbac` | `2c9e04c68eca491f155eb7516fe9ea80b7f3d67eeb64fa415984e1d78689cb65` |
| 175 | `710903bb5570f1964e22775b6617f70539e85c6e7a9671d5b1be3e3b50b832eb` | `817d60dbf658415027ff6788063cc7d2f2de9fc6bef1226ebd22698f1b39dd69` |

Run with the same catalog and build setup as rows 170 and 181. With
the rocJitsu runner configured, both CTests run catalog admission,
assembly and the shape-specific numerical checks.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$catalog" --stream-k-parts 4
for index in 166 175; do
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$out/row-$index.s" --solution-index "$index" --stream-k-parts 4
done
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
