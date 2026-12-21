# gfx942 BBS row 93 paired LDS comparison

One typed grouped GSU1 profile reuses the 64×48 DepthU128 paired LDS implementation for BF16 inputs and output. It removes the held scalar LLVM spills and matches the native output bit for bit. The native writer still issues about half as many instructions in CPU replay. Device timing is pending.

## Precision and launch contract

| Named comparison | A/B | MFMA accumulator | C/D | Launch checks |
| --- | --- | --- | --- | --- |
| HHS row 399 | FP16 | FP32 | FP16 | Packed and external GSU1 output verified. The narrow-output guard rejects multi-split direct output. |
| HSS row 399 | FP16 | FP32 | FP32 | Packed and external GSU1 output verified. Ordinary GSU1 and grouped GSU2 make zero data accesses. |
| BBS row 93 | BF16 | FP32 | BF16 | Packed and external GSU1 output verified. Ordinary GSU1 and grouped GSU2 make zero data accesses. |

All three use a full 144-byte, 29-field v3 packet. BBS declares BF16 pointers for A/B/D/C at bytes 32/40/72/80. The packed and external record strides are 124 and 196 bytes. The existing benchmark encodes the requested A/B and C/D storage and shares the mixed-bias fixture, using FP32 selector 0 and BF16 selector 7 for BBS. Its existing FP32 and FP16 encoders retain their prior bytes. [HHS comparison](gfx942-k1-row399-paired-lds.md) · [HSS comparison](gfx942-k1-row399-hss-paired-lds.md)

The pinned row is UID `0uR2vqiVXVLw` in the FreeSize K/K BBS catalog at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. It uses one LDS bank, 256 threads, three column fragments, PGR2, WGM1/XCC1, zero stagger and native cache flags 0/0. The same paired staging moves two-byte payloads into LDS. The existing BF16 MFMA interprets them and accumulates in FP32. At GSU1 the shared BBS epilogue writes BF16 D. The pinned writer's multi-split launch uses FP32 workspace planes and an output-conversion kernel. This named comparison covers grouped GSU1.

## CPU proof and resources

The writer and both paired builds match the CPU oracle for 43,474 BF16 D values and preserve 3,594 padding slots per image. The matched cases use aligned K256 and an irregular grouped launch with batched K129/K257 tails, shifted operands, odd pitches, active beta, null C, and FP32/BF16 bias. The full packet and preload match. Both generated images repeat byte for byte in assembly, object and linked output. Prior HHS/HSS manifests and their output and issue receipts still match. The pinned row 93 remains held in YAML selection.

| Packed CPU fixture | Pinned writer | Held scalar off / on | Paired off / on |
| --- | ---: | ---: | ---: |
| Aligned K256, four workgroups | 16,208 | 77,504 / 77,312 | 32,928 / 33,584 |
| Irregular mixed epilogues | 30,336 | 107,458 / 105,654 | 63,261 / 63,250 |

The paired kernel cuts aligned simulated wave issues by 57–58% versus held scalar LLVM and retains the same 768 MFMA and 512 128-bit LDS read issues as the writer. It issues 448 LDS writes where the writer issues 256. [Matched counters for both routes](gfx942-k1-row93-bbs-wave-issues.tsv)

| Image | LDS bytes | Metadata SGPR / VGPR | Scalar / vector spills | Private bytes | Text bytes |
| --- | ---: | ---: | ---: | ---: |
| Pinned writer | 32,256 | 76 / 111 | 0 / 0 | 0 | 19,884 |
| Held scalar off | 32,768 | 106 / 512 | 54 / 22 | 92 | 30,656 |
| Held scalar on | 32,768 | 106 / 461 | 52 / 0 | 0 | 30,208 |
| Paired off | 33,792 | 88 / 200 | 0 / 0 | 0 | 19,392 |
| Paired on | 33,792 | 88 / 204 | 0 / 0 | 0 | 19,584 |

The paired descriptors specify 96 SGPRs and 257 VGPRs. The native descriptor specifies 76 and 112. [Exact generated image hashes](../../gfx942-row93-paired.tsv)

## Prepare, verify and time

Use the pinned toolchain and writer setup in the [row 281 instructions](gfx942-k1-row281-paired-lds.md). Extract the BBS catalog under the same FreeSize tree and pass it to the shared preparer.

```bash
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
stage=$(mktemp -d)
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
catalog=aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml
git -C "$repo" show "$pin:$logic/$catalog" >"$stage/catalog.yaml"

export LLVM_SDK=/opt/rocm-7.2.4 ROCM_PATH=/opt/rocm CXX=/usr/bin/clang++-20
writer="$WRITER_TREE/projects/hipblaslt/tensilelite"
llvm="$LLVM_SDK/lib/llvm/bin"
(
  cd "$stage"
  export HIP_PATH="$LLVM_SDK" ROCM_PATH="$LLVM_SDK"
  export PATH="$LLVM_SDK/bin:$llvm:$PATH"
  export PYTHONPATH="$writer:$writer/Tensile/Tests/unit/characterization/_codegen:$ROCISA_SITE"
  export PYTHONDONTWRITEBYTECODE=1 PYTHONHASHSEED=0
  python3.11 "$component/bench/rebuild-gfx942-row281-native.py" --precision bbs --row 93 \
    "$stage/catalog.yaml" "$llvm" "$stage/native"
)
export PINNED_CATALOG="$stage/catalog.yaml" ORIGINAL_ROW93_BBS="$stage/native/original.hsaco"
PREPARE_ONLY=1 bash "$component/bench/gfx942-row281-paired.sh" verify row93-bbs
bash "$component/bench/gfx942-row281-paired.sh" verify row93-bbs
bash "$component/bench/gfx942-row281-paired.sh" time row93-bbs
```

Timing verifies both LTO builds first, alternates ordering and releases samples after both postverification passes. The existing rocJitsu runner accepts `--gfx942-row93-bbs-paired-read128` for that matched fixture set and `--gfx942-k1-grouped-single-split kk 64x48 bbs` for candidate rejection checks.
