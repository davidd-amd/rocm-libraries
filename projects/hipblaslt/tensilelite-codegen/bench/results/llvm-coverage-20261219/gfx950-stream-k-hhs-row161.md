# gfx950 HHS Stream-K row 161

The LLVM generator reuses its 160×32 four-part Stream-K queue, FP32 workspace
and ordered fold for the HHS T/T kernel. The typed request selects FP16 C and
D in the shared epilogue. The original and both device-LTO builds match
75,177 rounded FP16 outputs across four CPU cases, including batches, odd
M/N/K sizes and cancellation that exposes a change in FP32 fold order.
Physical GPU correctness and performance remain pending.

The 216-byte v3 launch packet matches all 41 argument metadata records from
the pinned writer. FP16 C and D are at bytes 120 and 112. The writer also
labels the flag pointer at byte 64 as FP16. The queue still uses 32-bit
counters, and the workspace at byte 104 still uses FP32 partials. Both LLVM
images use 13,188 bytes of LDS and zero scratch. Their AMDHSA metadata
version is 1.2. The original's metadata version is 1.1.

The replay checks FP32 workspace slots, queue flags, FP16 D padding and
guard elements directly. For each supported bias type, FP32 and FP16, a
separate fixture checks active beta, scale, bias and ReLU, and zero alpha
with null A and B. Removing ReLU changes 11,026 outputs. Seven malformed
four-part packets leave the output, workspace and flags intact. The existing
HSS and BSS 160×32 four-part assembly is byte-identical to its respective
baseline in both device-LTO builds.

| Linked image | SHA-256 |
| --- | --- |
| Original TensileLite writer | `4f3b5f6c5b580b97c3ac8d0c47275f1ca126cbb9d15dd5623e3d129fe95d38b0` |
| LLVM, device LTO off | `110a14dd1d5e121b17090a0c8d58028effff649172f2e5feaecba9df80b28fda` |
| LLVM, device LTO on | `c3e49c2d41405831c5a9137dcdd4af3096b5bbfa19b7ff65e75d514910282675` |

Use the Origami catalog `gfx950_Cijk_Alik_Bjlk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml`
at ROCm Libraries commit `507324fffa540b53e9e2d4da45ddce57742c5417`.
Its SHA-256 is `11fd84b6e2e8850eecabbc88970f630c6c9311f674ecb849eaa0c73bf75f6d70`.
Only row 161, UID `0uR2gHqZED0p`, is accepted from this source for
four-part Stream-K. Named and catalog output match exactly, and repeating
generation, assembly and linking reproduces each build's bytes.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
  --output "$out/row161-hhs.s" --solution-index 161 --stream-k-parts 4
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k(-rocjitsu)?$' \
  --no-tests=error --output-on-failure
```
