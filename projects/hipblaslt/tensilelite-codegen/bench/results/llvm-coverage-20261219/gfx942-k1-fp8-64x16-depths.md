# gfx942 grouped 64×16 FP8 at DepthU32 and DepthU128

**Four named profiles reused the existing FP8 staging, MFMA16 and output builders.** Each passed all packed and external CPU comparisons against its pinned TensileLite original with LTO on and off. DepthU128 consumes more registers and LDS than the original. GPU timing is pending. [Source and executable hashes](gfx942-k1-fp8-64x16-depths.tsv)

| DepthU | FP8 operand | Native row and UID | Named profile |
| ---: | --- | --- | --- |
| 32 | A | 3 · `0uR2vqB6VbEg` | `k1-64x16-mfma16-fp8-a-scaled-depth32` |
| 32 | B | 3 · `0uR2vqFrGu7p` | `k1-64x16-mfma16-fp8-b-scaled-depth32` |
| 128 | A | 69 · `0uR2vqB3haYF` | `k1-64x16-mfma16-fp8-a-scaled-depth128` |
| 128 | B | 69 · `0uR2vqFpWcN6` | `k1-64x16-mfma16-fp8-b-scaled-depth128` |

The typed request factory takes the reduction depth along with the tile and FP8 operand. The four profiles use the grouped GSU1 contract, M-contiguous A, K-contiguous B, FP16 C/D, FP32 accumulation and prefetch 2. The existing FNUZ widening and side-specific scale paths feed FP16 MFMA16. Each name fixes its depth. The generator rejects a conflicting depth, target, operand layout, C/D format, prefetch or split-workspace request before writing assembly. These profiles use explicit named selection. The 941 decisions across the two pinned YAML catalogs retain byte parity, including the rejected automatic selections for rows 3 and 69.

All four sets of 31 v3 launch fields match their pinned originals. The ABI uses a 160-byte kernel argument segment aligned to 8 bytes, 256 threads, wave64, and 11 preloaded dwords at offset zero. Packed records are 140 bytes with ScaleA/ScaleB addresses at 88/96. External records are 196 bytes with those addresses at 112/120.

| Fixture per record | K for DepthU32 / DepthU128 | Exact FP16 D per launch | Untouched D padding | Untouched D guards |
| --- | ---: | ---: | ---: | ---: |
| 64×16, one batch | 32 / 128 | 2,048 | 288 | 32 |
| 72×19, two batches | 65 / 257 | 5,472 | 672 | 32 |

Each launch uses two distinct records, separate D addresses, padded strides, active beta, and distinct ScaleA/ScaleB pairs. The checks verify both input records and their guards byte for byte. These 64×16 fixtures use the base epilogue. The existing 32×16 optional-epilogue checks also pass. Across both LTO modes, eight generated images match their respective originals on four fixtures each. Each generated image repeats byte for byte at the assembly, object and linked code-object stages. In each LTO mode, 23 scoped CTests pass, 31 prior assemblies match, and the four existing 32×16 and 64×16 FP8 names retain identical assembly, object and linked bytes.

| DepthU | Image | LDS bytes | VGPR metadata A / B | SGPR metadata A / B | SGPR spills A / B |
| ---: | --- | ---: | ---: | ---: | ---: |
| 32 | Native | 13,632 | 47 / 47 | 70 / 70 | 0 / 0 |
| 32 | LLVM LTO off | 13,824 | 84 / 84 | 78 / 78 | 0 / 0 |
| 32 | LLVM LTO on | 13,824 | 84 / 88 | 80 / 80 | 0 / 0 |
| 128 | Native | 54,272 | 78 / 80 | 70 / 70 | 0 / 0 |
| 128 | LLVM LTO off | 55,296 | 260 / 263 | 106 / 106 | 24 / 15 |
| 128 | LLVM LTO on | 55,296 | 252 / 260 | 106 / 106 | 58 / 84 |

All images have zero private scratch bytes and zero VGPR spills. The DepthU128 SGPR spills use vector lanes. The four DepthU128 assemblies contain 30–85 static `v_readlane_b32` or `v_writelane_b32` instructions, depending on side and LTO. The DepthU128 CTests gate zero private scratch and zero VGPR spills. DepthU32 and the existing DepthU64 tests require zero spills of either register class.

## Reproduce

Use ROCm 7.2.4 AMD LLVM revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e` and the matching standalone generator and shared raw runner. The reference solutions come from the gfx942 F8NH and HF8N HHS FreeSize catalogs at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, generated with the original writer at `72b46468583fbf282b8b207e756133547aefc3ad`. Check the native image hash against the TSV.

Set `SIDE=a` or `SIDE=b` and `DEPTH=32` or `DEPTH=128` in a fresh directory. Repeat for both LTO builds.

```sh
"$GENERATOR" --emit-config "k1-64x16-mfma16-fp8-${SIDE}-scaled-depth${DEPTH}" --target gfx942 --output image.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj image.s -o image.o
"$LLVM_BIN/ld.lld" -shared --no-undefined image.o -o image.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' image.s)

for workload in aligned tail; do
    for route in packed external; do
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" image.hsaco "$symbol" \
            --gfx942-k1-fp8-64x16-native "$workload" "$route" "$SIDE" "$DEPTH"
    done
done
```

Run the same fixture with each pinned original and its symbol. For registered checks, set `TL_ROCJITSU_GFX942_RUNNER` and `TL_ROCJITSU_GFX942_CONFIG` to add the numerical replays to the four always-available assembly tests.

```sh
ctest --test-dir "$BUILD" -R '^llvm-k1-gfx942-grouped-fp8' --no-tests=error --output-on-failure
```

To run the pinned natives through the same test entry point, place their objects in `$NATIVE_DIR` as `row3-a.hsaco`, `row3-b.hsaco`, `row69-a.hsaco` and `row69-b.hsaco`. Pass that directory explicitly to the test script.

```sh
python3 -B test_llvm_k1_yaml.py --program "$GENERATOR" --reference tests/fixtures/k1/kernel.s \
    --llvm-mc "$LLVM_BIN/llvm-mc" --llvm-readobj "$LLVM_BIN/llvm-readobj" --ld-lld "$LLVM_BIN/ld.lld" \
    --grouped-fp8-64x16 "$SIDE" --fp8-depth "$DEPTH" --rocjitsu-runner "$ROCJITSU_RUNNER" \
    --rocjitsu-config "$GFX942_PROFILE" --fp8-native-dir "$NATIVE_DIR"
```
