# gfx950 row 162 tile-local LDS A offsets

**The opt-in profile reduced dense CPU-emulated wave issues by 5.8% with device LTO off and 6.5% with it on, relative to the bounded-A profile.** The original, rotated, bounded-A and LDS-offset images are ready for a matched GPU comparison. GPU performance is unmeasured.

| M2560 × N1024 × K4096, 256 workgroups | Device LTO off | Device LTO on |
| --- | ---: | ---: |
| Original writer | 17,494,928 | 17,494,928 |
| Rotated PGR2 | 20,763,872 | 21,455,440 |
| Rotated with bounded A addresses | 20,505,800 | 21,122,068 |
| Rotated with bounded A and LDS A offsets | 19,317,608 | 19,759,124 |
| Difference from bounded A | −1,188,192 | −1,362,944 |

The earlier LLVM builder gives each A fragment a separate LDS address. The new profile uses a single per-lane base, then adds a constant for the row fragment and each MFMA step. The 160-byte physical row contains 128 bytes of FP16 data and 32 bytes of padding. Adjacent 16-row fragments are 2,560 bytes apart. The second MFMA step adds 64 bytes. LLVM folds the constants directly into both phases' `ds_read_b128` offsets. The scalar fallback continues to use the existing generic address builder.

```asm
ds_read_b128 v[102:105], v203 offset:2560
ds_read_b128 v[102:105], v203 offset:5120
ds_read_b128 v[102:105], v203 offset:7680
```

Both comparisons issue exactly 786,432 wide global reads, 2,643,200 LDS instructions, 1,310,720 MFMA instructions and 307,200 barriers. The A offsets remove 726,016/710,656 32-bit vector adds. LLVM's stock wait pass emits 196,608/65,536 fewer LDS-only waits. Global and combined waits have identical counts. The issue reductions are already included in the totals. The LDS allocation remains 30,212 bytes with no private scratch. The reported vector-plus-accumulator register count rises from 406 to 410 with LTO off and 397 to 401 with it on. The linked ELF shrinks by 128/192 bytes.

Both LTO builds match the original's 41 argument records and 216-byte packet, and exactly match dense D, FP32 partials and guards in memory- and wait-checked CPU replay. The address proof covers all 20,480 per-thread A fragment element addresses. The aligned, edge, tail and misalignment replays pass. Earlier profile assembly, including bounded A, stays byte-identical in each LTO build.

[Disjoint issued-instruction counts](gfx950-stream-k-row162-lds-a-offsets-instructions.tsv)

## Compare all four images on one gfx950

Run the [bounded-A build block](gfx950-stream-k-row162-bounded-a.md#build-and-compare-on-a-gfx950) in a checkout containing the LDS-offset profile. It builds the HIP runner, checks the pinned original and emits the rotated and bounded-A controls for each LTO mode. In the same Bash session, generate the new arm and verify all four images on both LTO modes before timing any kernel.

```bash
set -euo pipefail
for lto in OFF ON; do
  base="$out/$lto/rotate-lds-a-offsets"
  for run in first repeat; do
    "$out/build-$lto/generator-llvm-ordinary" --emit-config "$profile-bounded-a-lds-a-offsets" \
      --target gfx950 --output "$base-$run.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
      "$base-$run.s" -o "$base-$run.o"
    "$llvm/ld.lld" -shared --no-undefined "$base-$run.o" -o "$base-$run.hsaco"
  done
  for ext in s o hsaco; do cmp "$base-first.$ext" "$base-repeat.$ext"; done
  images=("$original" "$original_symbol" "$out/$lto/rotate-first.hsaco"
          "$out/$lto/rotate-bounded-a-first.hsaco" "$base-first.hsaco")
  sha256sum "${images[0]}" "${images[@]:2}" > "$out/$lto/lds-a-offset-images.sha256"
  "$out/k0-bench" --stream-k-row162-lds-a-offsets verify "${images[@]}" |
    tee "$out/$lto/lds-a-offset-verify.log"
done

for lto in OFF ON; do
  images=("$original" "$original_symbol" "$out/$lto/rotate-first.hsaco"
          "$out/$lto/rotate-bounded-a-first.hsaco" "$out/$lto/rotate-lds-a-offsets-first.hsaco")
  "$out/k0-bench" --stream-k-row162-lds-a-offsets time "${images[@]}" 12 120 |
    tee "$out/$lto/lds-a-offset-timing.partial.tsv"
  mv "$out/$lto/lds-a-offset-timing.partial.tsv" "$out/$lto/lds-a-offset-timing.tsv"
done
```

Timing checks the batched edge and dense case before sampling and reruns dense correctness before releasing the samples. Every round visits each arm once. Over 12 rounds each arm occupies every position and follows each other arm equally often. Compare the two bounded-A arms within each round to isolate LDS addressing. The other arms show the effect of bounding global A addresses and the comparison to the pinned production writer.
