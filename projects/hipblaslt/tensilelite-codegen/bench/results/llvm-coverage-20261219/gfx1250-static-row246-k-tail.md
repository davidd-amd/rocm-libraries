# gfx1250 row 246 with a partial last K block

Both LTO builds match the original on 8,192 FP32 workspace values
and 1,024 FP16 outputs for M32 N32 K4097, batch 1. The existing
eight-plane converter reproduces its prior bytes.

The pinned host allocates the 65 scheduled K blocks to eight ranks.
Rank zero owns blocks 0–8, ranks one through seven own eight blocks
each, and rank seven owns blocks 57–64. The last block contains one
logical K value. The ordinary split planner divides the complete
blocks first. This case uses the host ranges because a final D
comparison alone can miss a different contribution in a workspace
plane.

The existing contiguous-range lowering masks the last block. A and B
independently accept 4,097- or 4,160-element leading strides in the same
generated kernel. Each batch stride uses its operand's leading stride.
Native and LLVM replays agree for all four pairs. Nonzero data in the
padded portion does not contribute to the result. Too-short leading
strides and mismatched batch strides leave the workspace and D intact.
The pinned host chooses grid eight at 32,768 bytes of workspace and
grid one below that threshold.
Its packet uses `[65,0xfc0fc0fd,6,8,8,8]`.

An independent fixture marks every scheduled block and compares all
eight rank prefixes. Checks cover signed-zero alpha, malformed
packets, native launch ABI, guards and the final converter. The 14
prior parallel assemblies and 13 tree mains match in both builds.

```sh
profile=k0-32x32-wmma32-static-parallel-k4097-kk
"$build/generator-llvm-ordinary" --emit-config "$profile" --target gfx1250 --output "$out/row246-k4097.s"
"$build/generator-llvm-ordinary" --emit-converter "$profile" --target gfx1250 --output "$out/row246-k4097-converter.s"
ctest --test-dir "$build" --output-on-failure --no-tests=error -R '^llvm-k0-gfx1250-static-parallel-k4097'
```

[Device commands](../../README.md#verify-and-time-the-gfx1250-row-246-parallel-pairs)

[Linked image and replay receipts](gfx1250-static-row246-k-tail.tsv)
