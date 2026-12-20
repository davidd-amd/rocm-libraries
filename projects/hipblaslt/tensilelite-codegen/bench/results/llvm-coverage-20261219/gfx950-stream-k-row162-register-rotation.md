# gfx950 row 162 prefetch-2 register rotation

The named rotation profile keeps two-panel lookahead and removes
2,949,120 backedge register moves in the dense CPU replay. Total
issued wave instructions fall **15.52% with device LTO off** and
**17.52% with it on**. Output, partial workspace and guards match
exactly. The regular A32 and prefetch-1 profiles retain identical
assembly and code objects. GPU timings are pending.

## What changes

Regular prefetch 2 has one loop header and a fixed assignment for the
six carried operand vectors. Younger global loads issue during the
older panel's register lifetime. The two panels cannot share registers
while the older values are still needed for LDS publication. For LTO
off, LLVM assigns the younger values to `v[100:123]` and the older values
to `v[76:99]`. The older values die at six LDS stores. The backedge then
copies all 24 registers into the older tuple for the next iteration.

The named configuration turns on `alternate_operand_registers`. The
existing LLVM CFG transform clones the wide loop with another header,
shares the exit and alternates between the two loop phases. With LTO
off, the two hardware register sets are `v[80:103]` and `v[104:127]`.
With LTO on, they are `v[86:109]` and `v[110:133]`. Both phases issue the
younger loads before publishing the older panel. In the resulting ISA,
the first phase keeps the `vmcnt(5)` through `vmcnt(0)` waits, and the
second phase directly publishes operands that cleared those waits in
the previous phase. The scalar fallback and both profiles' 64-element
physical panel, ABI and output builder remain shared.
[LLVM reduction builder](../../../llvm-lds-reduction.cpp) ·
[One-panel comparison](gfx950-stream-k-row162-prefetch-depth.md)

## Matched CPU check

The bounds- and wait-checked rocJitsu replay used M2560 × N1024 × K4096
and 256 workgroups. It checked 2,621,440 output values and 10,485,760
FP32 partials per dispatch. Move counts are joined to the actual ELF
instruction addresses.

| Dense counter | LTO off, regular → rotation | LTO on, regular → rotation |
|---|---:|---:|
| Total issued wave instructions | 24,577,228 → 20,763,872 | 26,012,236 → 21,455,440 |
| Issued `v_mov_b32_e32` | 3,300,352 → 351,232 | 3,333,376 → 384,256 |
| Plain 32-bit moves per 1,000 MFMA | 2,518 → 268 | 2,543 → 293 |
| Issued `s_waitcnt` | 2,368,768 → 1,959,168 | 3,097,856 → 2,106,624 |
| ELF `.text` bytes | 30,336 → 30,976 | 30,976 → 31,424 |

Each replay issues 1,310,720 MFMA, 2,643,200 LDS instructions, 786,432
128-bit global loads and 307,200 barriers. The rotation profile emits
30 static MFMA instructions across the two wide phases and the scalar
fallback. The regular profile has 20. Both use 30,212 LDS bytes, have
zero private scratch and vector spills, and have the same vector and
accumulator register counts. Reported scalar spills change from 102
to 105 with LTO off and stay at 103 with it on.

The pinned ROCm 7.2.4 LLVM toolchain emits deterministic assembly,
object and linked bytes. Both builds preserve the original kernel's 41
launch fields and 216-byte packet. They pass the standard four-part,
active epilogue, zero-alpha null-input and invalid launch tests plus
22 aligned, edge, tail and misalignment holdout dispatches. The named
profile produces the same code bytes as the independently tested
rotation experiment.

| Device LTO | Rotation linked SHA-256 |
|---|---|
| Off | `728fee402f343719ed5e9c8394695992ff78b4c791d2b95606b5321063063272` |
| On | `6c56ea69466d616b790e44e7ac83f6d5f07f56e4e557a07342492e4543083c26` |

[Dense replay counts and linked image hashes](gfx950-stream-k-row162-pipeline.tsv)

## Reuse on gfx90a

The existing gfx90a K0 profile calls the same LLVM
`alternate_reduction_phases` helper. Its loop carries two 64-bit
loads through two LDS banks. gfx950 row 162 carries six 128-bit
loads in this schedule. Both cases use the helper to alternate
which register set feeds the next LDS publication. Each target
keeps its own loads, publication code and waits.

The matched gfx90a CPU comparison removed 2,048 operand copies
and reduced issued instructions by about 15% in both LTO modes.
The compared binaries kept the same 1,024 MFMA instructions,
LDS traffic, barriers and launch fields. All 12 CPU checks passed,
including the odd A-stride fallback.

## Compare all three A32 schedules on gfx950

Reuse `$out/a32-pgr2.hsaco` and `$out/a32-pgr1.hsaco` from the
[prefetch-depth recipe](gfx950-stream-k-row162-prefetch-depth.md#one-device-comparison).
Generate and link the rotated image with the same build and repeat
the procedure for both device-LTO modes. The runner verifies all
four images on both shapes before timing and checks the dense
shape again before printing samples.

```bash
set -euo pipefail
configuration=k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate
"$build/generator-llvm-ordinary" --emit-config "$configuration" --target gfx950 --output "$out/a32-pgr2-rotate.s"
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
  "$out/a32-pgr2-rotate.s" -o "$out/a32-pgr2-rotate.o"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$out/a32-pgr2-rotate.o" -o "$out/a32-pgr2-rotate.hsaco"
images=("$original" "$original_symbol" "$out/a32-pgr2.hsaco" "$out/a32-pgr1.hsaco" "$out/a32-pgr2-rotate.hsaco")
"$out/k0-bench" --stream-k-row162-register-rotation verify "${images[@]}"
"$out/k0-bench" --stream-k-row162-register-rotation time "${images[@]}" 12 120 \
  | tee "$out/timing-register-rotation-$lto.partial.tsv"
mv "$out/timing-register-rotation-$lto.partial.tsv" "$out/timing-register-rotation-$lto.tsv"
sha256sum "$original" "$out/a32-pgr2.hsaco" "$out/a32-pgr1.hsaco" "$out/a32-pgr2-rotate.hsaco" > \
  "$out/images-register-rotation-$lto.sha256"
```

Pair `pad-a32-pgr2-rotate` with `pad-a32-pgr2` within each round of
`row162_register_rotation_sample` to measure rotation at the same
lookahead distance. The `pad-a32-pgr1` arm measures the alternative
with one prefetched panel in the same session.
