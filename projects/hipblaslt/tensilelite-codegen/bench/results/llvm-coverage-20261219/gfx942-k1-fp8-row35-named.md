# gfx942 grouped scaled FP8 on B

**The row 35 named LLVM profile matches the original on both grouped routes in both LTO builds.** The change adds the 160-byte grouped launch and two record views. The existing code still loads and widens FNUZ bytes, stages FP16 operands in LDS, emits MFMA16 and applies the A and B scales in order. The 460 decisions in the pinned HF8N catalog remain unchanged. GPU timing is pending. [Pinned artifacts and results](gfx942-k1-fp8-row35-named.tsv)

The reference is HHS row 35, UID `0uR2vqFqAqhK`, from the gfx942 FreeSize HF8N grouped catalog at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A is FP16 and contiguous along M. B is E4M3 FNUZ and contiguous along K. C and D are FP16, the accumulator is FP32, and the 32×16 MFMA16 tile uses DepthU64, 128 threads, prefetch 2 and a single GSU partition.

| Packet or record | Bytes | Location of A/B scalar pointers |
| --- | ---: | --- |
| Linked v3 launch metadata | 160 | 104 / 112 for the field declaration |
| Selected packed record | 140 | 88 / 96 after the record begins |
| Selected external record | 196 | 112 / 120 after the record begins |

All 31 launch fields, alignment 8 and the 11-dword preload at offset zero match native. The grouped launch sends the common header and record pointer. The packed view removes the four-word launch header from the typed field list. The external view adds two pointers at the existing universal-record offsets. The argument join passes those pointers to shared output code, which computes `(alpha * scaleA) * scaleB`. Neither reduction nor output emission receives new code.

| CPU case per record | Exact FP16 D per launch | Untouched padding per launch | Untouched D guard slots per launch |
| --- | ---: | ---: | ---: |
| 32×16×64, one batch | 1,024 | 288 | 32 |
| 40×19×129, two batches | 3,040 | 672 | 32 |

Each launch uses two records with separate D buffers, scale pairs `(0.75, -0.5)` and `(0.5, 2.0)`, alpha 1.25 and beta 0.5. Both records and their guards are verified byte for byte. The fixtures use padded strides and disable row scale, bias and activation. Assembly, ELF object and linked HSACO repeat byte for byte. Per LTO build, seven invalid requests fail before writing and 19 existing assemblies stay byte-identical, including all six release v2 profiles and all six FP8 K0 profiles.

| Code object | LDS bytes | VGPR metadata | SGPR metadata | Scratch bytes |
| --- | ---: | ---: | ---: | ---: |
| Native | 15,104 | 47 | 70 | 0 |
| LLVM, LTO off | 15,104 | 160 | 94 | 0 |
| LLVM, LTO on | 15,104 | 164 | 96 | 0 |

All three report zero spills. The register difference is evidence for a device comparison and does not establish a runtime result.

## Reproduce

Use the standalone generator and shared raw replay runner. Build both device LTO modes using ROCm 7.2.4 AMD LLVM at revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Run these commands in a fresh directory for each mode.

```sh
"$GENERATOR" --emit-config k1-32x16-mfma16-fp8-b-scaled --target gfx942 --output row35.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj row35.s -o row35.o
"$LLVM_BIN/ld.lld" -shared --no-undefined row35.o -o row35.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' row35.s)

for workload in aligned tail; do
    for route in packed external; do
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" row35.hsaco "$symbol" \
            --gfx942-k1-fp8-row35-native "$workload" "$route"
    done
done
```

Use the same arguments with the pinned original image and its exported symbol. [Native and generated SHA-256](gfx942-k1-fp8-row35-named.tsv)
