# gfx1250 M/K HHS row-0 LLVM composition

The exact M/K HHS row 0 now emits through the named 256×128 K1 path. It reuses the one-bank 96 KiB DMA loop, transposed A LDS reader, direct K-contiguous B LDS reader and scalar FP16 C/D epilogue. The prior K/N HHS and M/K HSS assemblies remain byte-identical under both LTO modes.

## Correctness

The pinned native source is row 0, UID `0uU7R8YD1yui`. Both native and both LLVM LTO images passed each fixture in the packed and external routes with the original 29-field, 144-byte v3 argument contract. Exact FP16 D, output padding, allocation guards, grouped records, write bounds, races and LLVM LDS fragment addresses were checked.

| Fixture | D values | D padding slots | LLVM staging checked |
| --- | ---: | ---: | --- |
| M256×N256×K128, two workgroups | 65,536 | 4,120 | Four paired transfers, 98,304 exact in-range FP16 reads |
| M257×N128×K129 | 32,896 | 1,944 | Eight paired transfers, 66,177 exact in-range FP16 reads and 130,431 zeroed LDS slots |
| Full output with odd A pitch | 65,536 | 4,120 | Scalar fallback, zero Tensor DMA transfers |
| Three mixed epilogue records | 3,846 | 950 | Host alpha, scale, bias, activation and null inline operands |

Assembly, object, and HSACO repeat byte-for-byte in each LTO, and PGR1 is rejected. [Exact outputs and padding](gfx1250-k1-mk-hhs-row0-cpu.tsv)

| Image | SHA-256 | LDS | VGPRs | Private bytes |
| --- | --- | ---: | ---: | ---: |
| Native | `4518760d6c79d6e2a47d5ab7f6fef737a6ed4f32595aa2109c8472427e4686e7` | 224 KiB | 898 | 0 |
| LLVM LTO off | `d50eb976dd690de7ab6f9f16b2c0f86e357cba4b752a68a7d438d0d0a8290c94` | 96 KiB | 697 | 0 |
| LLVM LTO on | `4968d9394265561257c43e836ed55e5fa892f808a2c2a44dda416922918dce9b` | 96 KiB | 682 | 0 |

Use `--emit-config k1-gfx1250-gridbased-mk-256x128-hhs --target gfx1250 --output PATH`. The request requires the existing M-contiguous DMA, 256×128 paired DMA and large spatial clipping flags. It uses host alpha and needs no FP32 vector-output flag. The focused proof invokes the same existing row-0 checker used for K/N with the M/K layout and FP16 C/D.

Set `TL_GFX1250_K1_MK_HHS_ROW0_NATIVE` to the exact image at configure
time. The assembly test compares its 29 launch fields, and the rocJitsu
test runs the native and LLVM images on the same fixtures.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx1250-mk-hhs-row0(-rocjitsu)?$'
```

Run the [K/N reproduction commands](gfx1250-k1-kn-hhs-row0.md#reproduce-the-comparison)
with the M/K profile and `--gfx1250-gridbased-mk-hhs-row0` runner switch.
Use the M/K native image from the table and its exported symbol.
Physical GPU timing remains pending.
