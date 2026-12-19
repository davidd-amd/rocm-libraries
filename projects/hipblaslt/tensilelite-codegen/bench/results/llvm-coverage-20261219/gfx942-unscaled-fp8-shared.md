# gfx942 unscaled FP16 and FP8 FNUZ through the shared generator

The shared LLVM generator now emits the two unscaled gfx942 variants selected from the original writer’s catalog. Each linked image matches its original version-3 launch ABI and reproduces 2,032 FP16 results in buffer-checked CPU emulation. The checks pass with device LTO on and off.

| Proof | Result |
| --- | --- |
| Original linked host arguments | All 26 records match for each side, in a 136-byte packet with 8-byte alignment |
| Correctness | 512 matrix outputs for one aligned tile and 1,520 outputs across two batches with M, N and K edges |
| Bounds | Every case preserves the 512 output guards and padding cells |
| Incorrect stored width | Passing the same logical values in two-byte FP16 storage changes all 512 aligned outputs |
| Incorrect FP8 format | Passing the same-size OCP E4M3 encodings changes 510 of 512 aligned outputs |
| Determinism | Two runs per side and device LTO mode produce identical assembly, object and linked executable bytes |
| Existing paths | 68 preexisting configurations preserve exactly the same assembly |

Both incorrect storage inputs preserve all guards. They produce the same numerical diagnosis in the original and LLVM images.

## What the shared path does

Each application configuration selects the encoding for A and B independently. The batch stride and matrix index count stored elements. An FP8 side therefore uses one-byte address scaling and byte loads. The FP16 side keeps two-byte address scaling and half loads. LLVM widens FNUZ through its gfx942 conversion intrinsic and narrows the resulting FP32 value to FP16 before the shared LDS store. Traversal, prefetch, FP16 MFMA and the output loop use the same builders for either placement of FP8.

The application declares the 26 v3 fields for each side using the shared layout builder. The FP8 buffer is still an eight-byte pointer in the packet. Its metadata type is `fp8` at byte 32 for A or byte 40 for B. C and D are FP16 in both. The alpha/beta-only schema supplies typed null and zero values for absent row scales, bias and activation, so the output builder can still apply alpha and beta. The supported route is ordinary strided GSU 1. The 192-byte scalar-scale schema, other launch routes, and catalog admission need separate integration.

The generated objects use 14,848 bytes of LDS and zero scratch. The [coverage receipt](gfx942-unscaled-fp8-shared.tsv) records register counts and executable hashes separately for each mode. GPU performance remains unmeasured.

## Reproduce the proof

Use ROCm 7.2.4 AMD LLVM 22 revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Build the ordinary LLVM generator with the LDS pilot enabled in separate CMake builds with `TL_ENABLE_LLVM_LTO` set to OFF and ON. The receipts pin the two Equality catalogs and their solution 27, replayed with writer revision `72b46468583fbf282b8b207e756133547aefc3ad`. Keep the original YAML defaults and problem type when choosing the single solution.

```sh
generator-llvm-ordinary --emit-config k0-32x16-mfma16-fp8-a --target gfx942 --output kernel.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj kernel.s -o kernel.o
ld.lld -shared kernel.o -o kernel.hsaco
llvm-readobj --notes kernel.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE kernel.hsaco SYMBOL --gfx942-shared-fp8 a
```

Repeat with the corresponding `fp8-b` configuration and replay argument `b`. Use each executable’s own symbol. Compare its notes and replay output to the corresponding original writer executable. The focused CTest uses the existing gfx90a/gfx942 catalog verification entry and checks both FP8 argument lists, byte-repeatable output and wrong-target rejection. [Existing assembly parity](gfx942-unscaled-fp8-existing-assembly-parity.tsv)
