# gfx942 grouped BF16 64×128 MFMA32

**Both device LTO builds match the native row 919 on aligned and tail CPU cases.** The named 64×128 DepthU32 profile uses the existing BBS argument, LDS, reduction and output builders. LLVM selects its `32×32×8` BF16 intrinsic for this request. The profile is scoped to packed and external grouped GSU1 launches, and all 1,276 decisions in the pinned BBS catalog preserve their previous results. GPU timing remains pending. [Exact source and image hashes](gfx942-k1-row919-bf16-mfma32.tsv)

The native reference is row 919, UID `0uR2vqUvKFDt`, in `aquavanjaram_Cijk_Alik_Bjlk_BBS_BH_Bias_GG_HAS_SAV_UserArgs.yaml`. It uses BF16 A/B and C/D, FP32 accumulation, K-contiguous A, N-contiguous B, PGR2, four wave64 waves and the full bias, scale and activation epilogue. Both LLVM builds match the 29-field, 144-byte v3 packet with 8-byte alignment, 256 workitems and 11 dwords preloaded from offset zero. The packed and external record strides are 124 and 196 bytes.

| CPU replay case | Exact BF16 D values per image and route | Unchanged padding slots |
| --- | ---: | ---: |
| 64×128×64, one batch | 8,192 | 1,048 |
| 65×131×33, two batches | 17,030 | 1,882 |

All three images pass each case using the same ordinary allocations, active beta and no split-accumulation buffer. The checks also preserve both D and grouped argument-record guards. Each generated image reproduces its assembly, ELF object and linked bytes. LLVM's printed BF16 MFMA and the native writer's `bf16_1k` spelling assemble to the same encoding for the same operands.

| Code object | LDS bytes | VGPR metadata | SGPR metadata | Scratch bytes |
| --- | ---: | ---: | ---: | ---: |
| Original, one LDS bank | 12,800 | 80 | 72 | 0 |
| LLVM, LTO off | 30,976 | 256 | 74 | 0 |
| LLVM, LTO on | 30,976 | 248 | 74 | 0 |

The registered `llvm-k1-grouped-mfma32` test passed in both builds. It checks the BF16 opcode and packet, repeat bytes and rejection of DepthU64/128, PGR1, FP16 output, K-contiguous B and wide LDS copies. Twelve existing named assemblies per LTO match their prior bytes, including gfx942 FP16 MFMA32 at both tested depths, gfx90a full and compact MFMA32, and the existing gfx942 BF16 MFMA16 controls. [Artifact and CPU receipts](gfx942-k1-row919-bf16-mfma32.tsv)

## Reproduce

Use the standalone generator and shared raw replay runner from this source, host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Run in an empty directory for each device LTO setting.

```sh
"$GENERATOR" --emit-config k1-64x128-mfma-32x32x8-bbs --target gfx942 --output row919.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj row919.s -o row919.o
"$LLVM_BIN/ld.lld" -shared --no-undefined row919.o -o row919.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' row919.s)

for workload in aligned tail; do
    for route in packed external; do
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" row919.hsaco "$symbol" \
            --gfx942-k1-bbs-row919-native "$workload" "$route"
    done
done
```

Use the same replay command with the original HSACO and its exported symbol. The reference was captured from catalog commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`, writer `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. [Catalog, selected YAML and code-object SHA-256](gfx942-k1-row919-bf16-mfma32.tsv)
