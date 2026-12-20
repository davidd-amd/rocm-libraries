# gfx950 HHS Stream-K row 165

The 128×32 HHS kernel reuses the HSS layout that groups four FP32
partial values per workspace lane slot. The shared fold feeds the FP16
C/D epilogue already used by [HHS row 174](gfx950-stream-k-hhs-row174.md).
The typed configuration selects that combination for the exact catalog
row. The linked images use scalar workspace accesses.

Bounds-checked CPU replay matched the pinned writer and both LLVM LTO
builds on 75,177 rounded FP16 outputs and 300,708 valid FP32 partials.
A separate coordinate-marker case checked 13,510 outputs and 54,040
partials. Both cases check the queue flags, allocation guards and D
padding. The epilogue tests cover active beta, scale, ReLU, FP32 and FP16
bias, and zero alpha with null operands. Seven malformed schedules leave
the output, workspace and flags intact on both LLVM images.

The six schedule words at launch packet byte 72 reproduce the pinned
host solver for all five cases:

| M × N × K, batches | Schedule words | FP32 workspace |
| --- | --- | ---: |
| 320 × 32 × 385, 1 | `{4,12,0x40000003,4,1,8}` | 196,608 B |
| 321 × 35 × 513, 2 | `{5,48,0x4000000c,4,1,11}` | 786,432 B |
| 320 × 32 × 1280, 1 | `{10,12,0x40000003,4,2,8}` | 196,608 B |
| 481 × 67 × 897, 1 | `{8,48,0x4000000c,4,2,11}` | 786,432 B |
| 193 × 35 × 512, 2 | `{4,32,0x40000008,4,1,11}` | 524,288 B |

| Linked image | SHA-256 |
| --- | --- |
| Pinned TensileLite writer | `92a30cf4510122e77a02547fb4ca0b06cdc43d8a77bbb9f7aee3c4f8381fe4f2` |
| LLVM, device LTO off | `2bf96a3d9717ab003b05c8f429478a08cebf65690b4b23db5673656ca81f61c3` |
| LLVM, device LTO on | `9c0b621c6b1071977bb36932fbc081c4302fd40fddd2e967a22d6d8ec26da7b8` |

Both generated images match all 41 argument records of the native
216-byte packet, with wave64, 256 threads, 11,012 bytes of LDS and zero
scratch. Their assembly, object and linked images repeat within each LTO
mode. All 23 earlier Stream-K profiles match their previous assembly in
both modes. Physical GPU correctness and timing remain pending.

Use the [pinned HHS Origami catalog](gfx950-stream-k-hhs-row161.md).
Select row 165, UID `0uR2gHqZunlH`. Only rows 161, 165 and 174 from this
catalog are admitted for four-part Stream-K.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row165-hhs.s" --solution-index 165 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
