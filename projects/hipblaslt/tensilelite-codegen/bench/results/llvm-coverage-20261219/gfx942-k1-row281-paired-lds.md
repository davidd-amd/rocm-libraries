# gfx942 row 281 reuses MI210 paired LDS staging

The opt-in reduces LDS from **55,424 to 22,784 bytes** and cuts CPU-replayed wave issues by **41–53%** versus the existing two-bank LLVM kernel. It preserves the native row's FP16 inputs and output, grouping, launch ABI and full epilogue. The native image still issues fewer instructions. GPU timing is pending.

## Configuration and reuse

Row 281 of the HHS K/K FreeSize catalog is UID `0uR2vqwI49FG`. It uses 16×128 tiles, DepthU64, MFMA16×16×16, wave64, a 1×4 wave group, 1×2 fragments per wave, WGM1/XCC1 and a native one-bank layout. The paired LLVM variant calls the same staging helper as the MI210 path. The helper selects K-contiguous paired reads, 16 bytes of A padding and one DepthU64 LDS bank. The gfx942 request supplies its existing tile, operands and FP16 C/D.

The MI210 comparison uses a compact 104-byte packet. Row 281 uses the original full 144-byte packet with all 29 fields, 124-byte packed and 196-byte external records, and 11 preloaded words at offset zero. The typed request retains its bias, alpha-vector scaling and activation parameters. The default YAML row still emits the pinned two-bank bytes.

| HHS K/K source | DepthU | Wave group / fragment grid | Scope |
| --- | ---: | --- | --- |
| 16×128 row 281 | 64 | 1×4 / 1×2 | Paired-read128 opt-in |
| 48×64 row 251 | 64 | 1×4 / 3×1 | Existing scalar profile with three row fragments |
| 64×48 row 83 | 32 | 4×1 / 1×3 | Existing scalar profile at a different DepthU |
| 64×48 row 245 | 64 | 4×1 / 1×3 | Held by the existing scalar-spill resource check |

Turning on fragment PHIs produced identical assembly and code objects in the existing scalar and new paired modes, with LTO on and off. Copying only the paired operand flag and padding fails the generator's one-bank guard. The full staging helper supplies that bank geometry.

## What passed

| Image | Device LTO | Text bytes | LDS bytes | Note VGPRs / SGPRs |
| --- | --- | ---: | ---: | ---: |
| Native | — | 14,660 | 23,040 | 49 / 74 |
| Current LLVM | Off | 15,040 | 55,424 | 264 / 62 |
| Paired one-bank LLVM | Off | 13,312 | 22,784 | 132 / 84 |
| Current LLVM | On | 16,000 | 55,424 | 248 / 66 |
| Paired one-bank LLVM | On | 13,632 | 22,784 | 148 / 72 |

Each image has zero scratch and register spills. The paired descriptor reports next-free VGPR 169 in both LTO modes. The increase in SGPR use and the gap from the native VGPR count are relevant device timing variables. [Exact object and register receipts](gfx942-k1-row281-paired-resources.tsv)

Both LTO builds assemble, link and repeat byte for byte. The native CPU comparison checks 100,278 output values and 113,562 untouched slots per image in the established ABI fixture. The device workloads verify 40 raw launches across three arms and both routes, including a mixed epilogue, odd strides, an unlaunched prefix record, and aligned K128 and K256. Twenty separate first-tile launches use A or B with a logical span above 4 GiB and high virtual addresses. Their D values and padding agree. [Wave counts](gfx942-k1-row281-paired-wave-issues.tsv) · [Above-range receipts](gfx942-k1-row281-paired-above-range.tsv)

Removing either LDS barrier or the necessary preceding `lgkmcnt(0)` drain triggers an ordering failure in both builds. The first LDS publication follows `vmcnt(0)`. The named validator rejects the paired staging mutation for six neighboring names and also rejects different bank geometry, padding, compact packet and architecture. A rejected request writes no assembly.

## Reproduce on gfx942

Use host Clang 20.1.2 and ROCm 7.2.4 device Clang at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Rebuild the native object with the TensileLite writer at `72b46468583fbf282b8b207e756133547aefc3ad`, Python 3.11 and its rocIsa installation. The recipe checks the source catalog and resulting code-object hashes.

```bash
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
stage=$(mktemp -d)
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
catalog=aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_GG_HAS_SAV_UserArgs.yaml
git -C "$repo" show "$pin:$logic/$catalog" >"$stage/catalog.yaml"

export LLVM_SDK=/opt/rocm-7.2.4
export ROCM_PATH=/opt/rocm
export CXX=/usr/bin/clang++-20
writer="$WRITER_TREE/projects/hipblaslt/tensilelite"
llvm="$LLVM_SDK/lib/llvm/bin"
(
  cd "$stage"
  export HIP_PATH="$LLVM_SDK" ROCM_PATH="$LLVM_SDK"
  export PATH="$LLVM_SDK/bin:$llvm:$PATH"
  export PYTHONPATH="$writer:$writer/Tensile/Tests/unit/characterization/_codegen:$ROCISA_SITE"
  export PYTHONDONTWRITEBYTECODE=1 PYTHONHASHSEED=0
  python3.11 "$component/bench/rebuild-gfx942-row281-native.py" "$stage/catalog.yaml" "$llvm" "$stage/native"
)
export ORIGINAL_ROW281="$stage/native/original.hsaco"
export PINNED_CATALOG="$stage/catalog.yaml"
bash "$component/bench/gfx942-row281-paired.sh" verify
WARMUPS=6 ROUNDS=18 LAUNCHES=20 bash "$component/bench/gfx942-row281-paired.sh" time
```

Set `PREPARE_ONLY=1` for CPU preparation, metadata checks and deterministic image comparisons. The timing command verifies both LTO cohorts before timing, runs all six order permutations per cycle, checks each sample and performs a final correctness pass. Timing files appear only after both LTO runs pass. Keep the shape, K size, LTO setting and launch route together when comparing the GPU samples.

The optional four-arm comparison adds guarded addresses and a fixed-four output loop. [Bounded offsets and output unroll](gfx942-k1-row281-output-unroll.md)
