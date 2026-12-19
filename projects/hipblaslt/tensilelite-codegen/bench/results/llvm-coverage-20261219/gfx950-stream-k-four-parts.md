# gfx950 Stream-K four partials for HSS Origami row 162

**Both LLVM device LTO builds match the original writer's four-part workspace and final D in bounds-checked CPU replay.** The same launch and reduction builders handle two, three, or four partials. All 22 existing Stream-K assemblies retained their bytes across the two LTO builds.

## Pinned host and writer

Origami HSS row 162 at ROCm Libraries `507324fffa540b53e9e2d4da45ddce57742c5417` uses gfx950, a 160×32 output tile, DepthU128, 256 workitems, FP16 inputs, FP32 output and hybrid Stream-K. The original linked image SHA-256 is `9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae`.

The pinned `StreamK::Dynamic::computeSplit` and `partIterRange` were compiled from their original source bodies. With `staticGrid = 4 × tiles`, the solver selects four parts when the uneven-parts protocol is supported, at least four logical K blocks exist, and the workspace and flags fit. A capacity below either minimum falls back to whole tiles. At K=257, the solver selects three parts when four are requested. The standalone profile consumes four-part packets. The caller selects another profile when the host chooses a different count.

| M × N × K, batches | Launch words at byte 72 | K element range per part | FP32 workspace |
|---|---|---|---|
| 320 × 32 × 385, 1 | `{4,8,0x40000002,4,1,8}` | `[0,128), [128,256), [256,384), [384,385)` | 163,840 B |
| 321 × 35 × 513, 2 | `{5,48,0x4000000c,4,1,11}` | `[0,256), [256,384), [384,512), [512,513)` | 983,040 B |
| 320 × 32 × 1280, 1 | `{10,8,0x40000002,4,2,8}` | `[0,384), [384,768), [768,1024), [1024,1280)` | 163,840 B |
| 481 × 67 × 897, 1 | `{8,48,0x4000000c,4,2,11}` | `[0,256), [256,512), [512,768), [768,897)` | 983,040 B |

The six dwords are iterations per tile, total items, hybrid flag with split-tile count, partials per tile, base iterations per item and launch grid. The packet starts `{1,0,0x2000,grid}`. Offset 104 contains the FP32 workspace address. A workspace slot is 20,480 bytes and indexed by `tile × parts + part`. Offset 64 points to eight 128-byte queue counter lines followed by one arrival counter per split tile. The host reserves one flag slot per partial after the queue lines.

## What the replay proved

| Check | Result |
| --- | --- |
| Workspace and D | The original and both LLVM images matched 300,708 valid FP32 partial values and 75,177 FP32 D values bit for bit against the same CPU reference. Workspace guards and output padding stayed intact, and queue and arrival counters returned to their initial values. |
| FP32 addition order | Inputs produce partials of `(+2^28, -2^28, 1, 3)` on even rows and `(+2^28, 1, -2^28, 3)` on odd rows. Adding in ascending part order yields 4 and 3. A right fold or a balanced tree changes the result for at least one row. |
| Final output | Separate cases ran active alpha, beta, row scale, bias, and ReLU, and alpha zero with null A/B. Removing ReLU changed 11,026 D values, so the oracle detects a missing activation. |
| Launch validation | Seven invalid packets left D, workspace, and flags unchanged. These include a valid three-part packet sent to the four-part kernel, too few K blocks or queue workers, and missing workspace. |
| Earlier schedules | Each of the 11 existing named profiles matched every assembly byte from before the change in each LTO build and passed the linked CPU replay and ABI checks. |

The queue trace recorded 112 item claims, 38 termination claims, and 112 arrivals in each image. It checked the queue and arrival address for every atomic and confirmed that only the last part wrote each tile. Both LLVM builds exercised all four possible last-arriving parts.

The standalone generator preserves the original's 41 argument records, 216-byte segment, eight-byte alignment, wave64, and 256-workitem group. A typed part count drives validation, queue indexing, partitioning, and the existing ordered fold. The last arrival reuses its local accumulator at its part's position, loads the other partials and writes D once. Logical 128-element K blocks are independent of the 32-element LDS staging blocks.

| Linked GEMM | LDS bytes | VGPR metadata count | Scratch bytes |
| --- | ---: | ---: | ---: |
| Original writer | 54,784 | 177 | 0 |
| LLVM device LTO off or on | 13,188 | 256 | 0 |

These are assembly and CPU emulator checks. Physical GPU correctness and performance are unmeasured.

## Reproduce

The original came from `gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml` at ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`. Emit solution 162 with the pinned `KernelWriterAssembly.py` and rocisa, then assemble and link for gfx950. [Pinned catalog](https://github.com/ROCm/rocm-libraries/blob/507324fffa540b53e9e2d4da45ddce57742c5417/projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx950/gfx950/Origami/gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml#L26168) · [Catalog and executable hashes](stream-k-four-part-artifacts.tsv)

Build `generator-llvm-ordinary` with the LLVM ordinary path and LDS pilot enabled. Repeat with `TL_ENABLE_LLVM_LTO=OFF` and `ON`. The verified device compiler is ROCm 7.2.4 AMD LLVM revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Set `build`, `llvm_bin`, `out`, `runner`, and `gfx950_profile` to the local build and functional rocJitsu inputs.

```sh
for run in first repeat; do
  "$build/generator-llvm-ordinary" --emit-config k0-160x32-sk5-split4-depth128 \
    --target gfx950 --output "$out/$run.s"
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 \
    -filetype=obj "$out/$run.s" -o "$out/$run.o"
  "$llvm_bin/ld.lld" -shared "$out/$run.o" -o "$out/$run.hsaco"
done
for ext in s o hsaco; do cmp "$out/first.$ext" "$out/repeat.$ext"; done

symbol=tensilelite_stream_k5_split4_depth128
export TL_ROCJITSU_CHECK_BUFFERS=1
"$runner" "$gfx950_profile" "$out/first.hsaco" "$symbol" --gfx950-stream-k-split4-depth128
"$runner" "$gfx950_profile" "$out/first.hsaco" "$symbol" --gfx950-stream-k-epilogue split4-depth128
"$runner" "$gfx950_profile" "$out/first.hsaco" "$symbol" --gfx950-stream-k-split4-depth128-rejections
```

Run the first two replay commands with the original linked image and its symbol to repeat the original-writer comparison. Use `ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k' --output-on-failure` for the full profile suite, including the assembly and ABI checks. [Before and after assembly hashes for all existing profiles](stream-k-four-part-regression.tsv)
