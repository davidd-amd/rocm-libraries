# gfx950 grouped K1 release-v2 comparison

The named LLVM profile `k1-gfx950-release-v2` consumes the same packed and external v2 records as ROCm 7.2.4 solution **478706**. With device LTO on and off, both routes match every FP32 result bit for bit on the CPU. The unchanged v3 K0, K1, and 16×16 control emit identical assembly in both builds. [Exact ABI and linked-image records](gfx950-grouped-release-v2-abi.tsv)

The pinned solution uses FP16 A/B, FP32 accumulation and C/D, K-contiguous A, N-contiguous B, a 16×16 tile, DepthU 32 and PGR2. The shared GEMM builder handles both launch ABIs. v2 selects its own inline metadata and packed record offsets. Packed D starts at byte 16 of a v2 record and byte 56 of the equivalent v3 record. The external record uses the same 196-byte layout for both. Its reserved word at byte 164 is zero in all replay inputs. The generated v2 profile accepts packed and external GSU1 launches for this comparison.

| CPU check per image | Shipped | LLVM LTO off | LLVM LTO on |
| --- | ---: | ---: | ---: |
| Packed and external launches | 8 | 8 | 8 |
| Exact FP32 D values | 51,232 | 51,232 | 51,232 |
| Untouched output padding slots | 44,370 | 44,370 | 44,370 |
| GSU2 and ordinary launches with zero data requests | — | 3 | 3 |
| Exact ordered ELF argument records | 29 | 29 | 29 |
| ELF kernarg segment bytes / alignment | 144 / 8 | 144 / 8 | 144 / 8 |
| Raw descriptor kernarg-size word | 0 | 144 | 144 |
| Preload words / offset | 11 / 0 | 11 / 0 | 11 / 0 |
| LDS bytes | 6,528 | 6,528 | 6,528 |
| Vector / scalar registers | 64 / 70 | 108 / 74 | 100 / 76 |
| Private bytes / vector spills / scalar spills | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |

The replay compares default, aligned, skewed nine-record, and sparse 129-record inputs. It also checks both D allocation guards and the complete packed or external argument allocation. The prior installed hipBLASLt public selector found no gfx950 grouped solution for the skewed nine-record case within a 128 MiB workspace allowance. Direct dispatch of the identified kernel reaches and checks that case. The evidence covers raw CPU replay. Physical loader acceptance of the descriptor difference, public API integration, and timing remain open. This named profile has no automatic catalog admission. See the [earlier public selector results](../k0-k1-cpu-campaign-20261218/README.md) and [pinned release catalog evidence](grouped-k1-production-abi.tsv).

See the [FP16-output v2 comparison](gfx950-grouped-release-v2-hhs.md) for the separate HHS profile. The [K/K and M/N comparison](gfx950-grouped-release-v2-layouts.md) covers alternate operand layouts with FP32 and FP16 C/D.

## Extract the original

The `.co` comes from ROCm 7.2.4 hipBLASLt 1.2.2, revision `dabb6df2b9`. Set `rocm` to that installation or unpacked package root. The extraction command works with its `clang-offload-bundler`.

```bash
rocm=/opt/rocm-7.2.4
co="$rocm/lib/hipblaslt/library/TensileLibrary_HH_SH_HA_Bias_GG_SAV_UA_Type_HS_HPA_Contraction_l_Alik_Bjlk_Cijk_Dijk_gfx950.co"
printf '%s  %s\n' '95c3b923f9fdcd403c7e0af1c0b42b1e8ed36b1579bb088dbea2300bb1454fb5' "$co" | sha256sum -c -
"$rocm/lib/llvm/bin/clang-offload-bundler" --unbundle --type=o --targets=hipv4-amdgcn-amd-amdhsa--gfx950 \
  --input="$co" --output="$PWD/gfx950-478706.hsaco"
printf '%s  %s\n' '5f6a1ad80506f0106d6b6eefa1ae90cc08f37cf953f7b563ceaa8249d768b021' "$PWD/gfx950-478706.hsaco" | sha256sum -c -
```

## Run the focused checks

Set `source` to the codegen component directory, `llvm_config` to the pinned LLVM SDK's `llvm-config`, `runner` to the existing `gfx1250_gemm_replay` rebuilt with the v2 modes, and `profile` to the gfx950 raw rocJitsu JSON configuration. Use absolute paths. Pass the extracted original to add both raw native routes to CTest. The SHA check rejects any other original before dispatch.

```bash
for lto in OFF ON; do
  build="build-v2-$lto"
  cmake -S "$source" -B "$build" -DCMAKE_BUILD_TYPE=Release \
    -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
    -DTL_ENABLE_LLVM_LTO="$lto" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_ROCJITSU_GFX950_RUNNER="$runner" -DTL_ROCJITSU_GFX950_CONFIG="$profile" \
    -DTL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE="$PWD/gfx950-478706.hsaco"
  cmake --build "$build" --target generator-llvm-ordinary
  ctest --test-dir "$build" --output-on-failure -R '^(llvm-k1-gfx950-release-v2(-rocjitsu)?|llvm-ordinary-kernel)$'
done
```

The assembly check verifies all 29 argument records and deterministic assembly and object bytes. With the runner configured, the replay check verifies deterministic linked images, both candidate packet routes, and invalid routes. The optional original adds an independent metadata check and the same input packets on the exact released image.
