# Quad-permute workspace for gfx950 HHS row 165

The opt-in quad-permute variant keeps the 128-bit workspace loads and stores and
removes 121 static `s_waitcnt` sites caused by lane exchange in each LTO build.
CPU replay matches the pinned writer on both workspace alignments. Hardware
correctness and timing remain pending.

## What changed

Four neighboring lanes own the four FP32 components of each packed workspace
slot. The first vector implementation gathers three components before the
leader's store. On reload it waits for one 128-bit load, broadcasts the four
words, then selects each lane's component. LLVM emits `ds_bpermute_b32` for
both exchanges and waits for their LDS pipeline results before the store or
selection can use them.

The new `packed_quad` lowering exchanges the same words using LLVM's
`amdgcn.update.dpp` intrinsic. It supplies a constant selector for each of the
four lanes in the quad. The compiler emits `v_mov_b32_dpp ... quad_perm`.
It still waits for the global loads. The lane exchange no longer uses the LDS
pipeline. The partial locations and fold order, acquire and release protocol,
launch argument packet, and scalar and first-vector selections stay unchanged.

| Assembly or resource metric | First vector OFF | Quad OFF | First vector ON | Quad ON |
|---|---:|---:|---:|---:|
| 128-bit loads / stores | 64 / 16 | 64 / 16 | 64 / 16 | 64 / 16 |
| DS lane exchanges / quad-permute moves | 304 / 0 | 0 / 304 | 304 / 0 | 0 / 304 |
| Wait sites | 217 | 96 | 219 | 98 |
| Wait sites naming `lgkmcnt` | 136 | 15 | 136 | 15 |
| Wait sites naming `vmcnt` | 82 | 82 | 84 | 84 |
| `s_nop` sites | 44 | 59 | 95 | 110 |
| VGPRs | 208 | 204 | 200 | 196 |

There are still eight workgroup barriers, two cache writebacks, two
invalidations and two wrapping atomics in each generated version. LDS storage
is 11,012 bytes and scratch usage is zero. These are static compiler results.

## Evidence

The new image matches all 41 original ELF argument records and the 216-byte
launch ABI. Assembly, object and linked code object repeat byte for byte in each
LTO mode. The scalar and first-vector assembly match their previous builds.

Bounds-checked rocJitsu replay checks ordered and uneven four-part folds,
workspace markers, seven malformed schedules, null A/B, FP16 and FP32 bias,
scale, beta and ReLU. The shared HIP fixtures cover an aligned workspace and a
four-byte offset from 16-byte alignment. In both LTO builds they match the
pinned original's CPU reference for all 52,356 FP16 output elements, 209,424
valid FP32 workspace partials, flags and allocation guards.

| Device LTO | Quad-permute linked SHA-256 |
|---|---|
| OFF | `ee1406d5acdb19e7cbae1cfa4589e12c1dabc47b53391ed25008cfe2543e38b5` |
| ON | `f36e4f8baa0b11f93d727fd19a74733cd9f48d15b9f1defb88c9b4b5a8545d21` |

## Compare all four images on gfx950

Use the [row 165 device handoff](gfx950-stream-k-hhs-workspace-device.md) to
build the HIP runner, pinned writer, scalar LLVM and first vector LLVM images.
Then emit and link the quad-permute profile for both LTO configurations.

```bash
for lto in OFF ON; do
  base="$out/$lto/row165-quad"
  "$out/build-$lto/generator-llvm-ordinary" --emit-config \
    k0-128x32-sk5-split4-depth128-hhs-workspace-quad --target gfx950 --output "$base.s"
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  "$out/k0-bench" --stream-k-row165-workspace-quad verify "$original" "$original_symbol" \
    "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco" "$base.hsaco"
done
```

For each LTO mode, look for residues 0 and 4 in `row165_workspace_mod16` and
four `stream_k_catalog_verified` records per fixture. The same packet, D,
FP32 partials, queue and counters are checked for each image.

After verification, run the timing action for one LTO configuration. It checks
all four images on both alignments again before collecting samples on the
aligned fixture. It rechecks output and workspace after sampling. The timing
counts are positive multiples of 12 so each image occupies each position
three times and follows each other image four times per sample cycle, including
round boundaries. A complete warmup cycle precedes the first timed round.

```bash
lto=OFF
"$out/k0-bench" --stream-k-row165-workspace-quad time "$original" "$original_symbol" \
  "$out/$lto/row165-scalar.hsaco" "$out/$lto/row165-vector.hsaco" \
  "$out/$lto/row165-quad.hsaco" 12 60
```

The 60 rounds produce 60 samples for each of `original`, `scalar-workspace`,
`ds-vector-workspace` and `dpp-vector-workspace`. Each `row165_workspace_sample`
row gives the round, position, part count, variant and microseconds from HIP
events. The existing `--stream-k-row165-workspace` command still compares the
three images named in its separate runbook.
