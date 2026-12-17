# gfx1250 LLVM staging and correctness

**K0 has four runnable staging choices.** Scalar, wide A, wide B, and wide A+B all
assemble and pass rocJitsu checks at AMDGPU backend O1 and O2,
with device LTO on and off. K0 passed 367,936 extended checks. K1 passes both
grouped launch routes in all four compiler builds. Physical GPU timing is
still needed to choose a staging mode.

## What changes in K0

| Staging | Eligible load path | LDS per workgroup | O2 VGPRs off / on | O2 SGPRs off / on |
| --- | --- | ---: | ---: | ---: |
| Scalar | Scalar half loads for both operands | 0 B | 70 / 70 | 74 / 70 |
| Wide A | Two 16-byte loads supply a lane's A fragment | 0 B | 48 / 49 | 70 / 64 |
| Wide B | Each work-item loads and publishes one 16-byte segment of the shared B tile | 2,048 B | 78 / 78 | 74 / 74 |
| Wide A+B | Both eligible paths in the same K iteration | 2,048 B | 58 / 58 | 70 / 71 |

The register counts come from the linked metadata with device LTO off and on,
respectively. All four O2 choices report zero private-segment bytes. K0 keeps
the original 176-byte launch argument layout.

The A guard requires an aligned row address and a complete K block. B also
requires a full workgroup tile in N and a stride that keeps every row aligned.
A partial block or an unaligned operand uses scalar loads. The first barrier
makes the whole B tile visible to every wave. The second completes the reads
before any wave can overwrite those LDS addresses in the next K block.

```mermaid
flowchart LR
    G["16-byte B load"] --> W["Wait for global data"]
    W --> L["Write shared B tile"]
    L --> P["Wait and synchronize workgroup"]
    P --> F["Read each wave's WMMA fragment"]
    F --> R["Wait and synchronize before reuse"]
```

In the O2 LTO-on assembly, LLVM turns the eligible A path into two
`global_load_b128` instructions 32 bytes apart. The eligible B path issues one
`global_load_b128` and one `ds_store_b128` per wave, with each lane accessing
its assigned segment. LLVM then emits sixteen `ds_load_u16` instructions to
gather each lane's B fragment. The B path trades global loads for shared-memory
reads and two workgroup barriers. The hardware comparison measures that trade.

## What was checked

| K0 check | Profiles | Dispatches passed | What it proves |
| --- | ---: | ---: | --- |
| Operand grid | 16 | 262,144 | Aligned and unaligned operands, odd strides, edge tiles and K tails match CPU GEMM and preserve D padding. |
| Fractional grid above 4 GiB | 8 O2 | 93,312 | Fractional inputs, longer K, two batches and nonzero beta match CPU GEMM at high addresses. |
| Partial grid mapping | 16 | 12,480 | A launch prefix writes only the expected output tiles, including signed block mapping and incomplete XCC stripes. |

- The full K0 smoke covers strides, tails, pointer arrays, optional output
  work, split-K workspace and the original gfx1250 writer's conversion kernel.
  K1 covers packed and 196-byte external records, a nine-record holdout and
  distinct scale, bias and activation settings in one grouped launch.
- Changing either wide A's second load offset or one B LDS read address
  fails the CPU GEMM comparison on the first tile.
- The rocJitsu wait checker reports two possible relative VGPR reads per K0
  image. The emitted epilogue bounds the index to 0 through 7, while all
  flagged registers are above v7. Removing the real load wait before the
  wide-B LDS store produces a separate diagnostic at that store.
- Two full CTest configurations passed all 97 tests, including the optional
  rocJitsu tests. A fresh comparison against `39259a2ed1c` matched all
  13 existing target and configuration pairs for gfx90a, gfx942, gfx950 and
  gfx1100, including both LTO settings where supported. Assembly, object and
  linked code object matched in every pair.
- K0's freshly built gfx90a and gfx1100 code objects also matched CPU GEMM
  and D padding on the one-tile and multiple-tile rocJitsu fixtures. gfx90a
  ran with both LTO settings and gfx1100 ran with LTO off.
- A separate clean package from `066a716d5e3` reproduced all 16 gfx1250 K0
  assemblies, objects and linked code objects byte for byte. The package
  ran 31 repeatability rounds for each profile.

The emulator results use rocJitsu's functional model from
`e87e18890e8f55caf444e6d7051c2a9e33c67b49`. The clocked configuration stalled
before an empty dispatch completed and supplied no timing result.
Builds use host Clang 20.1.2 and the ROCm 7.2.4 AMD LLVM 22.0.0git SDK.

## Repeat the K0 correctness grids

Build the prefetch-0 package with `--prefetch 0 --lto on --lto off` and
build the replay tool. Then run this in Bash.
`profile_dir` is the package directory. `replay` and `sim_config` are the
paths to `gfx1250_gemm_replay` and `gfx1250_mi455x.json`.

```bash
set -euo pipefail
shopt -s nullglob
images=("$profile_dir"/*-backend-o[12].hsaco)
test "${#images[@]}" -eq 16
for image in "${images[@]}"; do
    symbol=$(awk '$1 == ".amdhsa_kernel" { print $2; exit }' "${image%.hsaco}.s")
    test -n "$symbol"
    "$replay" "$sim_config" "$image" "$symbol" --operand-grid
    "$replay" "$sim_config" "$image" "$symbol" --mapping-grid
    if [[ "$image" == *-backend-o2.hsaco ]]; then
        "$replay" "$sim_config" "$image" "$symbol" --fractional-grid
    fi
done
```

[Build and replay instructions](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu) ·
[Hardware comparison commands](../../README.md#prepare-gfx1250-images-for-a-hardware-comparison)
