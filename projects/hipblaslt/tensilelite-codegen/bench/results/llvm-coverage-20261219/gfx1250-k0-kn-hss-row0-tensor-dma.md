# gfx1250 ordinary K/N HSS row 0 with Tensor DMA

The opt-in path reuses the grouped A+B Tensor DMA publisher for an ordinary 256×128, DepthU64 gfx1250 kernel. Both LTO modes match the pinned writer's FP32 results and 176-byte launch ABI in CPU replay. For an aligned full tile, the CPU model issues 45–47% fewer wave instructions than LLVM scalar staging. Physical GPU timing is pending.

## What changes

Workgroup wave zero publishes one DepthU panel per operand into LDS using the LLVM Tensor DMA intrinsics. A uses 32 KiB for 256×64 FP16 values and B uses 16 KiB for 64×128. The shared publish, wait and workgroup barrier protect the two 32-wide WMMA steps that consume the panel. The existing B transpose reader and ordinary FP32 output code remain in use.

The candidate requires ordinary strided GSU1. Full spatial tiles, complete K panels, 16-byte-aligned matrix bases and pitches divisible by eight FP16 elements use Tensor DMA. The selected source problem is M128 N128 B1 K128, so it takes the scalar path because M is smaller than the 256-row macro tile. Tail, edge, odd-pitch, shifted-buffer and alpha-zero fixtures also take the scalar path. The pinned writer remains the correctness reference for both paths.

## CPU checks

| Fixture | A+B DMA panel pairs | FP32 D values checked | D padding checked |
|---|---:|---:|---:|
| Pinned M128×N128×K128 | 0 | 16,384 | 24 |
| Full M256×N128×K128 | 2 | 32,768 | 2,072 |
| Multi-tile M512×N256×K384 | 24 | 131,072 | 4,120 |
| K129, odd A pitch, or shifted B | 0 each | 32,768 each | 2,072 each |
| M257×N129×K129, B2, including zero-alpha and zero-beta | 0 each | 66,306 each | 3,918 each |

The observer compares all 589,824 requested FP16 addresses in the multi-tile case and the exact LDS addresses used by live lane fragments in both physical WMMA steps. It checks nonzero M/N/K panel origins, operands above 4 GiB, bounds and race reports. GSU2, packed, external and pointer-array controls execute with the kernarg segment mapped and matrix or record storage unmapped. The preexisting scalar image fails that guard check on a global FP16 load, demonstrating that the fixture catches operand access. Separate epilogue fixtures verify scale, FP32 and FP16 bias, ReLU, optional inputs and D padding.

The scalar ordinary, grouped K/N HHS and StaticGrid row 30 assembly are byte-identical to their saved controls with LTO off and on. Each DMA build repeats exactly at the assembly, relocatable and linked-object stages. All 33 v3 argument fields match the original, including 176 bytes with eight-byte alignment, wave32 and a 128-thread workgroup. Four focused CTests pass in each LTO mode. The option defaults off, and requesting the DMA profile from the disabled generator fails before writing output.

## What the model measured

Aligned M256×N128×K128, one workgroup. Register counts come from ELF metadata.

| Image | Wave instructions | WMMA instructions | LDS | VGPRs | VGPR spills |
|---|---:|---:|---:|---:|---:|
| Pinned writer | 11,088 | 512 | 112 KiB | 894 | 0 |
| LLVM scalar, LTO off | 106,760 | 512 | 0 | 695 | 0 |
| LLVM DMA, LTO off | 56,612 | 512 | 48 KiB | 712 | 0 |
| LLVM scalar, LTO on | 116,840 | 512 | 0 | 695 | 0 |
| LLVM DMA, LTO on | 64,696 | 512 | 48 KiB | 711 | 0 |

The DMA path issues 5.1–5.8 times as many modeled wave instructions as the writer on this fixture. [Model and code-object data](gfx1250-k0-kn-hss-row0-tensor-dma-model.tsv) Device performance can be measured after testing the same launch inputs on gfx1250 with the native, scalar and DMA images.

## Reproduce

The ordinary source is `gfx1250/GridBased/gfx1250_Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs.yaml` row 0, UID `0uU7R8rX4YL5`, at source pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original linked object SHA-256 is `a57135a7d2f3044c1256f58b759809b8d60c18ae64fa2f2f2adb5286a30d4a6d`.

Use the existing pinned LLVM 22 configure flags and set `TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA=ON`. Set `TL_GFX1250_K0_KN_HSS_ROW0_NATIVE` to the original object. Set the existing `TL_ROCJITSU_GFX1250_RUNNER` and `TL_ROCJITSU_GFX1250_CONFIG` paths to enable bounds-checked numerical replay. Configure one build per `TL_ENABLE_LLVM_LTO=OFF|ON`.

```bash
cmake --build "$build" --target generator-llvm-ordinary
ctest --test-dir "$build" -R '^llvm-k0-gfx1250-kn-hss-row0(-dma)?(-rocjitsu)?$' --output-on-failure
"$build/generator-llvm-ordinary" --emit-config k0-256x128-depth64-wmma32-tensor-dma \
  --target gfx1250 --output ordinary-kn-row0-dma.s
```

The corresponding scalar control is `k0-256x128-depth64-wmma32`. Candidate linked SHA-256 values from the pinned SDK and compatible build switches follow.

- LTO off `b5bbcde929bedf6b4b540d417ddd242a6700ef0dfaa6aaed1550057ac8539e65`
- LTO on `0ac41cd8a9c861900f3ac8a6ce503f7406307131417791694944528c74ebd194`

## Verify the three images on gfx1250

This command checks the pinned writer, scalar LLVM and Tensor DMA LLVM on a
96-CU gfx1250 device. It uses one 176-byte ordinary strided GSU1 packet per
fixture, with identical buffer addresses and pitch fields for the three
launches. It checks FP32 D and D padding against the CPU result, then
checks input contents and allocation guards. The command verifies two
device LTO builds and writes a receipt after every launch has passed.

| Fixture | Workgroups | What it checks |
|---|---:|---|
| M128 N128 K128 | 1 | Exact source problem and compact pitches. The partial M tile uses scalar fallback. |
| M256 N128 K128 | 1 | Complete tile and aligned A/B, eligible for DMA. |
| M256 N128 K129 | 1 | Aligned A/B with a partial K panel. |
| M257 N129 K129, two batches | 8 | M/N/K boundaries and padded batch strides. |
| M19 N17 K7, two batches | 2 each | Per-row scale and ReLU with FP32 and FP16 bias separately. |

The pinned writer and LLVM images have the same 33 v3 metadata fields.
The writer's raw descriptor reports 0 explicit kernarg bytes, preloads 26
dwords at offset 0 and allocates 112 KiB fixed LDS. The LLVM descriptors
report 176 explicit bytes and zero preload, with 0 KiB LDS for scalar and
48 KiB for DMA. The loader and launches must succeed with those original
descriptors on the device. CPU replay and image inspection establish the
input contract. Device verification and timing are pending.

Run from the codegen component with the pinned ROCm 7.2.4 installation,
including its LLVM 22 assembler, linker, and reader. Set `NATIVE_ROW0_HSACO`
to the exact linked writer image from the CPU proof above. Set
`BUILD_LTO_OFF` and `BUILD_LTO_ON` to the two configured generator builds
with the ordinary Tensor DMA option enabled. The validator checks all five
linked SHA-256 pins and descriptor fields before it calls HIP.

```bash
set -euo pipefail

rocm=${ROCM_PATH:-/opt/rocm}
llvm_bin="$rocm/lib/llvm/bin"
export LD_LIBRARY_PATH="$rocm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
out=$(mktemp -d)

c++ -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" bench/k0-bench.cpp -L"$rocm/lib" \
  -Wl,-rpath,"$rocm/lib" -lhipblaslt -lamdhip64 -o "$out/k0-bench"

for mode in off on; do
  case $mode in
    off) build="${BUILD_LTO_OFF:?set BUILD_LTO_OFF}" ;;
    on) build="${BUILD_LTO_ON:?set BUILD_LTO_ON}" ;;
  esac
  cmake --build "$build" --target generator-llvm-ordinary
  for arm in scalar dma; do
    profile=k0-256x128-depth64-wmma32
    if [[ $arm == dma ]]; then profile+=-tensor-dma; fi
    artifact="$out/$arm-$mode"
    "$build/generator-llvm-ordinary" --emit-config "$profile" --target gfx1250 --output "$artifact.s"
    "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
      "$artifact.s" -o "$artifact.o"
    "$llvm_bin/ld.lld" -shared --no-undefined "$artifact.o" -o "$artifact.hsaco"
  done
done

python3 bench/verify-gfx1250-ordinary-row0.py \
  --bench "$out/k0-bench" --llvm-readobj "$llvm_bin/llvm-readobj" \
  --native "${NATIVE_ROW0_HSACO:?set NATIVE_ROW0_HSACO}" \
  --scalar-off "$out/scalar-off.hsaco" --scalar-on "$out/scalar-on.hsaco" \
  --dma-off "$out/dma-off.hsaco" --dma-on "$out/dma-on.hsaco" > "$out/verify.tsv"
cat "$out/verify.tsv"
```

A complete receipt contains 18 verified launches per device LTO mode and
ends with `campaign_complete`. The receipt includes the active target, CU
count, HIP versions, artifact hashes and one result per fixture and image.
