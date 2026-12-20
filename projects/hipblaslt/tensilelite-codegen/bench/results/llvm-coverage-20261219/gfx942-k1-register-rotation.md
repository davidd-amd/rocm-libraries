# gfx942 grouped K1 register rotation

The optional A+B profile removes 1,240 executed operand copies from
the K1024 aligned replay. Prefetch stays at two panels. The rotated
kernel passes exact output and guard checks against the pinned writer
with either LTO setting. Device timing is pending.

## Select the two grouped arms

Both arms use gfx942 HSS row 0's 16×16 tile, DepthU32, MFMA16, wave64,
64 workitems, FP16 A/B, FP32 accumulation and C/D, A contiguous along
K, B contiguous along N, and two padded LDS banks. The named request
sets `alternate_operand_registers`. It reuses the same LLVM loop CFG
transform as gfx950 Stream-K row 162. The shared helper runs on the
aligned A+B path. Odd A or B retains the same scalar-stage policy.
[Shared LLVM reduction builder](../../../llvm-lds-reduction.cpp)

```bash
"$build/generator-llvm-ordinary" --emit-config k1 --target gfx942 \
  --output "$out/regular.s" --lds-copy register128
"$build/generator-llvm-ordinary" --emit-config k1-register128-pgr2-rotate \
  --target gfx942 --output "$out/rotate.s"
```

The target, PGR2, both-wide staging, HSS types and K/N layout belong
to this named request. The default, A-only and B-only selectors still
use their previous staging and scheduling. The generated ELF symbol
is the existing grouped K1 symbol.

## What changes in the emitted code

The regular loop carries two `<8 x half>` values across a single
backedge. Two 128-bit younger loads issue during the older values'
lifetimes. MFMA reads the current LDS bank, then the older values
publish to the other bank. LLVM emits eight moves to put the younger
values into the registers expected at the loop entry. The aligned
replay takes that edge 31 times in each of five workgroups. Rotation
lets each A/B tuple stay in its registers as the two loop phases
alternate.

For LTO off, the newer loads of the first rotating phase target
`v[4:7]` and `v[28:31]` at ELF PCs `0x49e8` and `0x49f4`. It writes
the previous operands from `v[0:3]` and `v[24:27]` after `vmcnt(1)`
and `vmcnt(0)`. The second phase writes `v[4:7]` and `v[28:31]` to
the other LDS bank without a second pair of waits on those values.
The other phase's older operands already cleared the first waits.
The staging size, publication after MFMA and two-bank addresses are
unchanged at the configuration boundary.

## CPU proof and tradeoff

All 54 CPU dispatches compare the pinned native, scalar, B-only,
regular A+B and rotating images. Both LTO builds run packed and
external records with aligned buffers, an odd A stride and an odd B
stride. Each dispatch includes 32×16×1024 and 16×48×1024 records and
checks 1,280 D values, output guards and argument-record contents.
rocJitsu runs bounds and wait checks throughout. The odd-stride
candidate falls back to scalar in both modes, with five additional
issued instructions in each packed replay.

| Packed aligned replay | LTO off, regular → rotation | LTO on, regular → rotation |
|---|---:|---:|
| Total issued wave instructions | 18,887 → 14,502 | 19,207 → 14,667 |
| Issued `v_mov_b32_e32` | 1,295 → 55 | 1,295 → 55 |
| Issued `s_waitcnt` | 1,783 → 1,483 | 1,783 → 1,483 |
| ELF `.text` bytes | 10,496 → 10,752 | 10,688 → 10,944 |

The aligned A+B pair retains 320 issued 128-bit loads and 320 MFMA
instructions. Both images keep all 29 writer argument fields, the
144-byte launch segment, 124-byte packed records and 196-byte
external records. They use 6,528 LDS bytes, zero private segment and
no register spills. Reported vector and scalar registers are unchanged
within each LTO build. Repeat assembly, objects and linked images
match byte for byte. The six previous scalar, B-only and A+B images
and six gfx950 A32 profile assembly outputs stay byte-identical.

| Device LTO | Rotating linked SHA-256 |
|---|---|
| Off | `4929d9369b1e9c24021f4044a3acaf5211732d5f621e0ab7f101e31a60765daf` |
| On | `5f46dc77ca51d85732155863c2e66bddecec01809012cd4e533016148a19188b` |

The reference is the gfx942 row-zero writer image pinned by the
existing hardware runbook. Use the same host compiler, device LTO,
problem and launch route to compare both profiles. The CPU counts
identify fewer executed copies and waits. GPU timing must measure
whether those changes outweigh the extra code bytes.
[Pinned native writer and launch ABI](gfx942-k1-register128-device.md)

[Verify and time the matched GPU cohort](gfx942-k1-register-rotation-device.md)

[Run the K1024 comparison](gfx942-k1-register-rotation-long-k.md)
