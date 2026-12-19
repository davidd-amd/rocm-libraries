# gfx942 32×64 DepthU128 HHS catalog selection

**Six more source rows reuse the gfx942 HHS DepthU128 kernel builders.**
The pinned gfx942 sample grows from 160 to 166 accepted rows across 81
files and 2,719 solutions. Both the ten tested 64×32 selections and the
150 earlier accepted rows retain their named configurations.

The new configuration uses a 32×64 macro tile, a 1×4 wave group, a
2×1 fragment grid per wave, and the catalog's 16×16×1 workgroup shape.
It reuses the existing MFMA16, LDS staging and output builders. The
A/B/C/D pointers are FP16, both inputs are contiguous along K, and the
accumulator is FP32. The selector requires `standalone-v3-176`.

| Solution index | Workgroup mapping | XCC stripes | Stagger | Source split flags |
| --- | ---: | ---: | --- | --- |
| 23 | 8 | 1 | Off | Neither flag |
| 51 | 8 | 1 | 8, 512-byte stride, map 0 | Round robin |
| 186 | 8 | 1 | 8, 512-byte stride, map 0 | Round robin and coalesced |
| 200 | 8 | 1 | 8, 512-byte stride, map 1 | Round robin |
| 211 | 8 | 1 | 8, 256-byte stride, map 1 | Neither flag |
| 248 | 1 | 8 | Off | Round robin |

Both device LTO builds emit the same assembly, relocatable object and
linked code object as the named request for every selected row. All 33
argument records match the pinned original. The six source rows become
one original writer object. Each mapped launch was still checked with
its own source packet.

The scalar reference agrees with the original and both LLVM builds
for 21 source-setting launches and 251,904 checked FP16 output cells.
The checks include scale vector, FP16 bias, beta and ReLU, and both
complete and partial workgroup grids. For row 248, a 16-workgroup grid
and a five-workgroup prefix use eight XCC stripes. The prefix writes
10,240 outputs and leaves 24,344 slots untouched. Reducing the XCC count
to one changes 8,192 slots in each of the three images. Removing ReLU
in the row 51 replay changes 4,149 outputs in each.

| Linked resource | Original writer | LLVM LTO off | LLVM LTO on |
| --- | ---: | ---: | ---: |
| LDS bytes | 27,136 | 59,904 | 59,904 |
| Vector registers | 79 | 309 | 304 |
| Scratch bytes | 0 | 0 | 0 |

The same raw witness also passed again with the earlier 64×32 kernel.
To run the eight-XCC prefix after building the existing rocJitsu replay
target, use the symbol from the code object's metadata.

```sh
TL_ROCJITSU_CHECK_BUFFERS=1 "$replay" "$gfx942_profile" "$hsaco" "$symbol" \
  --gfx942-hhs-depth128 32 64 1275592705 16385 prefix
```

Catalog commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c` and source
SHA-256 `292c6449ee71d123100da75c4bf6523a47f1d1fa39c1c758e3e43036a296ac96`.
The original writer and ROCm 7.2.4 LLVM pins are the same as in the
[64×32 verification](gfx942-64x32-depth128-hhs.md).

[Artifact receipts](gfx942-32x64-hhs-selection.tsv) · [Source packet receipts](gfx942-32x64-depth128-source-packets.tsv)
