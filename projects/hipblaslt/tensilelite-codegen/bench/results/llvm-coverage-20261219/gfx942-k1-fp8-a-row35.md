# gfx942 grouped scalar-scaled FP8 on A

**The named FP8-on-A profile matches native row 35 on both grouped routes in both LTO builds.** The existing FP8-on-B command and its explicit PGR2 form retain their prior assembly bytes. Both sides now use the same typed request builder, with an operand choice that selects the FNUZ input and the corresponding packed record declaration. LDS staging, FP16 MFMA16, scalar scaling and FP16 output use the shared builders. [Exact source and executable hashes](gfx942-k1-fp8-a-row35.tsv)

The reference is HHS row 35, UID `0uR2vqB5i1xx`, from the gfx942 FreeSize F8NH grouped catalog at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A is one-byte E4M3 FNUZ and contiguous along M. B is FP16 and contiguous along K. C and D are FP16. The 32×16 MFMA16 tile uses FP32 accumulation, DepthU64, 128 threads, PGR2 and GSU1.

The 31 v3 launch fields match native, including the 160-byte segment and 11-dword preload at offset zero. FP8 on A changes only the A and B pointer types relative to the existing FP8-on-B packet. Packed record stride remains 140 and external stride remains 196. The shared argument join supplies the two record-specific scalar pointers to the output builder in either route. The fixture uses two output allocations, distinct ScaleAB pairs and active beta. It uses padded strides and disables optional bias, row scale and activation.

| CPU case per record | Exact FP16 D per route | Untouched padding per route | Untouched D guard slots per route |
| --- | ---: | ---: | ---: |
| 32×16×64, one batch | 1,024 | 288 | 32 |
| 40×19×129, two batches | 3,040 | 672 | 32 |

Each mode passed all four packed and external native comparisons. Both argument records and their guards remain intact. Assembly, ELF object and linked image reproduce byte for byte. Existing FP8-on-B images also preserve exact object and linked bytes and match all four of their native replay logs. The new `llvm-k1-gfx942-grouped-fp8-a` check verifies metadata, repeat bytes, FNUZ widening and seven invalid requests. The 11 focused CTests passed per mode. Twenty-three prior assembly controls and all 941 source decisions in the two pinned mixed FP8 catalogs stay exact per mode. The source row remains a named comparison.

| Code object | LDS bytes | VGPR metadata | SGPR metadata | Scratch bytes |
| --- | ---: | ---: | ---: | ---: |
| Native | 15,104 | 47 | 70 | 0 |
| LLVM, LTO off | 15,104 | 160 | 94 | 0 |
| LLVM, LTO on | 15,104 | 164 | 96 | 0 |

All three report zero spills. GPU timing is pending.

## Reproduce

Use the standalone generator and shared raw replay executable with the grouped FP8 fixture. Build both device LTO modes using ROCm 7.2.4 AMD LLVM at revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Run these commands in a fresh directory for each mode.

```sh
"$GENERATOR" --emit-config k1-32x16-mfma16-fp8-a-scaled --target gfx942 --output row35-a.s
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj row35-a.s -o row35-a.o
"$LLVM_BIN/ld.lld" -shared --no-undefined row35-a.o -o row35-a.hsaco
symbol=$(awk '/^[[:space:]]*\.amdhsa_kernel / {print $2; exit}' row35-a.s)

for workload in aligned tail; do
    for route in packed external; do
        TL_ROCJITSU_CHECK_BUFFERS=1 "$ROCJITSU_RUNNER" "$GFX942_PROFILE" \
            row35-a.hsaco "$symbol" --gfx942-k1-fp8-row35-native "$workload" "$route" a
    done
done
```

Repeat the raw commands with the original HSACO and its exported symbol, using the same gfx942 simulator profile. Run `ctest --test-dir <build> -R '^llvm-k1-gfx942-grouped-fp8(-a)?$' --no-tests=error --output-on-failure` for both metadata checks. [Native and generated image receipts](gfx942-k1-fp8-a-row35.tsv)
