# gfx950 Stream-K rows 170 and 181

Both rows use the existing four-part queue, scalar workspace, reduction
and fold builders. Compared with row 162, their smaller M tile heights
change the number of wave fragments. The two new symbols include the tile
shape. Row 162 keeps its symbol and assembly.

| Row | Tile and DepthU | LDS | Scratch | Linked SHA-256 with device LTO off |
| --- | --- | ---: | ---: | --- |
| 170 | 96×32, 128 | 8,836 B | 0 B | `98d32f9484cbb575084ecd108d429f3136d94946ee30c039c6b1a8720a5c1c36` |
| 181 | 32×32, 128 | 4,484 B | 0 B | `45098b3397e69ca21fe1d29db597a7c64ddb4957fc102b0f5c21175596390865` |

Both LTO modes match the 41 original argument records in the 216-byte
packet, wave size, workgroup size and preload. Original and LLVM kernels
match FP32 workspace partials and final D on four cases with ordered
cancellation, batches, tails, edge tiles and a nonuniform grid. Three
epilogue cases also pass. The checks detect seven malformed launch
packets per row and nine unsupported or mutated catalog requests per
build. All 30 assembly outputs for the prior named Stream-K profiles,
including row 162's staging experiments, match their previous bytes.
Hardware correctness and timing for the new shapes are pending.

Use the [same HSS T/T Origami YAML as rows 31 and 111](README.md#catalog-selection-for-gfx950-stream-k)
and run with device LTO off and on. With the rocJitsu runner configured,
CTest assembles and links the named profiles, replays the shape-specific
fixtures, and compares YAML-selected assembly with named assembly.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$catalog" --stream-k-parts 4
for index in 170 181; do
  "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
    --output "$out/row-$index.s" --solution-index "$index" --stream-k-parts 4
done
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
