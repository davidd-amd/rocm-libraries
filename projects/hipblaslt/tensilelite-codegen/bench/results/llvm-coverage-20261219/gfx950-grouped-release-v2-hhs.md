# gfx950 grouped v2 FP16-output comparison

[Exact ABI and linked-image records](gfx950-grouped-release-v2-hhs-abi.tsv).

The named `k1-gfx950-release-v2-hhs` profile reuses the v2 launcher and shared FP16 C/D epilogue. On CPU replay, both device LTO builds match the installed ROCm 7.2.4 HHS solution **475760**. Across eight packed and external launches per image, the replay checks 51,232 exact FP16 D values and 44,370 untouched slots, plus input record and D allocation guards. The inputs include active beta, independent matrix pitches, edge tiles and batched problems.

The pinned HHS solution and the HSS comparison have the same K-contiguous A, N-contiguous B, 16×16 tile, wave64, DepthU32, PGR2 and GSU1. The argument offsets, packet strides and workgroup mapping are identical. The v2 ELF metadata changes only the C and D pointer types to FP16. Matrix addressing and stores use the existing FP16 C/D configuration. The external reserved word remains zero in both profiles.

| Metric | Shipped HHS | LLVM HHS LTO off | LLVM HHS LTO on |
| --- | ---: | ---: | ---: |
| Matching ordered v2 argument fields | 29 | 29 | 29 |
| ELF kernarg bytes / alignment | 144 / 8 | 144 / 8 | 144 / 8 |
| Raw descriptor kernarg-size word | 0 | 144 | 144 |
| Preload words / offset | 11 / 0 | 11 / 0 | 11 / 0 |
| LDS bytes | 6,528 | 6,528 | 6,528 |
| Vector / scalar registers | 60 / 70 | 108 / 74 | 100 / 76 |
| Private bytes / vector spills / scalar spills | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |

New assembly, objects and linked images repeat byte for byte. The generated image rejects GSU2 and ordinary launch requests before any data-memory access. The existing HSS v2 and the v3 K0, K1 and 16×16 assembly outputs are byte-identical in both builds. This is a raw CPU comparison. The earlier public selection limit is recorded for the HSS profile. Public API selection, physical loader behavior and GPU timing for HHS remain unverified. [HSS v2 proof and build settings](gfx950-grouped-release-v2.md)

## Run the focused checks

Use the [HSS build settings](gfx950-grouped-release-v2.md#run-the-focused-checks) for both device LTO modes. After extracting the pinned original below, pass `-DTL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE="$PWD/gfx950-475760.hsaco"` to CMake. The image is optional. With a configured runner, the HHS replay always exercises the generated image and adds the native comparison when the image is supplied.

```bash
ctest --test-dir "$build" --output-on-failure -R '^llvm-k1-gfx950-release-v2-hhs(-rocjitsu)?$'
```

## Reproduce the direct comparison

Build the generator once with each device LTO setting and rebuild the shared rocJitsu runner with the `--gfx950-k1-release-v2-hhs` mode. Set `generator` and `runner` to the executable paths and `profile` to the gfx950 raw rocJitsu JSON. Repeat the comparison below separately for each generator build.

```bash
rocm=/opt/rocm-7.2.4
co="$rocm/lib/hipblaslt/library/TensileLibrary_HH_HH_HA_Bias_GG_SAV_UA_Type_HH_HPA_Contraction_l_Alik_Bjlk_Cijk_Dijk_gfx950.co"
printf '%s  %s\n' 'bcfd1044dbc564b39fa0352dd1ca9c77b64c3247b6d1acbe5c00200a6773fc09' "$co" | sha256sum -c -
"$rocm/lib/llvm/bin/clang-offload-bundler" --unbundle --type=o --targets=hipv4-amdgcn-amd-amdhsa--gfx950 \
  --input="$co" --output="$PWD/gfx950-475760.hsaco"
printf '%s  %s\n' '440d739795be0c7197e28ff60e13413517fff75fad9c0b0e71f7a235015b74de' "$PWD/gfx950-475760.hsaco" | sha256sum -c -
native_symbol=$("$rocm/lib/llvm/bin/llvm-readobj" --notes gfx950-475760.hsaco | awk '$1 == ".symbol:" { sub(/\.kd$/, "", $2); print $2 }')
"$generator" --emit-config k1-gfx950-release-v2-hhs --target gfx950 --output k1-hhs-v2.s
"$rocm/lib/llvm/bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj k1-hhs-v2.s -o k1-hhs-v2.o
"$rocm/lib/llvm/bin/ld.lld" -shared --no-undefined k1-hhs-v2.o -o k1-hhs-v2.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" gfx950-475760.hsaco "$native_symbol" --gfx950-k1-release-v2-hhs > native.txt
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" k1-hhs-v2.hsaco tensilelite_grouped_release_v2_hhs --gfx950-k1-release-v2-hhs > llvm.txt
cmp native.txt llvm.txt
TL_ROCJITSU_CHECK_BUFFERS=1 "$runner" "$profile" k1-hhs-v2.hsaco tensilelite_grouped_release_v2_hhs --gfx950-k1-release-v2-guards
```
