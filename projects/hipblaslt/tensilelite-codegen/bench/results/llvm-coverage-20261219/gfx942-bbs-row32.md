# gfx942 BBS row 32 with four split-K workspace planes

**One compact BF16 solution now uses the shared 128×128, MFMA16,
DepthU64/PGR2 split-K builder.** It uses A contiguous in M, B
contiguous in K and an interleaved four-split workgroup order.
The existing FP32 workspace and conversion grid calculations
also serve the compact BF16 converter. Hardware correctness and
timing remain unmeasured.

| Check | Result |
| --- | --- |
| Matched GEMM launch ABI | 26 ordered v3 argument records, 136 bytes, wave64, workgroup 256, 11 preload words |
| BF16 conversion ABI | 96 explicit bytes, 352 bytes with hidden arguments, three host-selected widths |
| FP32 workspace partials | 1,123,860 values matched on six complete workloads per image |
| BF16 final D | 280,965 matrix values and 15,497 padding slots checked per image |
| XCC8 workgroup order | Two physical groups in a 16-group packet touch 32,256 slots in splits 0 and 2 of N tile zero. The remaining workspace slots and D keep their sentinels. |
| Negative checks | Moving either workspace pointer fails its oracle. Wrong split count, round-robin order or coalesced K issue no memory operations. |
| Repeatability | Two emissions per LTO mode match at the assembly, object and linked stages. |
| Earlier gfx942 HHS profiles | All eight assemblies across rows 303, 95, 327 and 119 and both LTO modes match their established hashes. |

The pinned host packs the catalog defaults as `0x00100004` for
stagger and the four interleaved splits and `0x4c080006` for
WGM6, XCC8 and the 304-CU group. The new typed split layout
records the workgroup order along with the number of workspace
planes. Its launch guard accepts the verified ordinary
non-coalesced interleaved GSU4 packet. The prior HHS four-plane
layouts use their existing round-robin guard. The converter
uses the same packed column and batch strides, workspace plane
size and grid as the HHS compact converter and selects
`Cijk_SB_PostGSU4_VW1`, `VW2` or `VW4`.

The current LLVM kernels use 65,536 bytes of LDS. The pinned writer
uses 33,792 bytes. All three images declare zero private scratch.
The writer reports 136 bytes in ELF launch metadata and zero in
the descriptor's separate size word. LLVM reports 136 in both places.
Each image passed the same bounds-checked replay. The CDNA integration and workspace unit CTests pass
in both build modes. The 72 pinned gfx942 Equality catalogs contain
3,929 solutions. The opt-in selects exactly rows 32, 95 and 303.

## Reproduce

Use `aquavanjaram_Cijk_Ailk_Bljk_BBS_BH_UserArgs.yaml` in the gfx942
Aquavanjaram Equality library from ROCm Libraries
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The catalog SHA-256 is
`0812da4d9ac3372afcebbdc0359c7891f4d43d4f6466f98798593b42bf6b325d`.
The verified source row is 32 with UID `0uR2vpfNfhVx`. Capture the
native assembly and converter using the
[row 327 pinned writer and compiler setup](gfx942-k0-split-row327.md#repeat-the-comparison),
the exact row 32 declarations, and `GlobalSplitUPGR=4`.

| Linked artifact | SHA-256 |
| --- | --- |
| Pinned native writer | `e931a0eb9cfde5f8aaeb85c2fde0d4c44d2ea2735179763f737b4130ad22225e` |
| Pinned BF16 converter | `a3363069de206a717f1229b6e46ba7c926fcff3a9c6804ec4199d17c5745f5f0` |
| LLVM device LTO off | `2495f8186ad94eaee181f4d0307a9b128f23724017806506d04efddf391d24bd` |
| LLVM device LTO on | `9d908c57b9424baef7875f516bc10958fa19044e19923a7e53d0efae9f596af8` |

Use ROCm 7.2.4 and separate generator build directories for both
device LTO modes.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --output "$out/kernel.s" \
  --solution-index 32 --narrow-split-workspace 4 --launch-abi standalone-v3-136
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$llvm_bin/ld.lld" -shared --no-undefined "$out/kernel.o" -o "$out/kernel.hsaco"
for image in "$original" "$out/kernel.hsaco"; do
  symbol=$("$llvm_bin/llvm-readobj" --notes "$image" | awk '/^    \.name:/{print $2; exit}')
  TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$gfx942_profile" "$image" "$symbol" \
    --gfx942-narrow-split-row32 "$converter"
done
ctest --test-dir "$build" -R '^(llvm-k0-gfx90a-kernel|gsu-workspace-test)$' \
  --no-tests=error --output-on-failure
```

## Verify on a gfx942 device

Set `FOUR_SPLIT_ROW=32` and follow the
[shared four-plane device commands](gfx942-hhs-rows303-95.md#verify-on-gfx942-hardware).
Use the BF16 original GEMM and converter hashes above. The HIP runner tests
the BF16 inputs, the four FP32 workspaces and final BF16 D for both device
LTO builds.
