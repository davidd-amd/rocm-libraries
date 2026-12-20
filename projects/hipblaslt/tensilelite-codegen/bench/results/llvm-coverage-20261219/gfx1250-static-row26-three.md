# gfx1250 HHS row 26 with three StaticGrid workgroups

The shared LLVM generator now produces `k0-64x32-wmma32-static-three`. Both device-LTO modes match a native writer replay on all 2,048 FP16 D values and both 2,048-element FP32 workspace planes. The launch clears both completion flags and preserves the unused owner plane and all guards. The paired predecessor, one-wave prototypes and existing gfx950 Stream-K kernels retain their assembly bytes.

## What the native launch proves

The source is the same pinned gfx1250 HHS Equality solution 26, UID `0uZr0wJDoYJC`, produced by writer `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The test retains one aligned 64×32×256 tile with FP16 A/B/C/D, FP32 accumulation, A contiguous in M, B contiguous in K, DepthU64, PGR2, WMMA wave32, 128 threads and fixed grid 3. The same 216-byte v3 packet carries the header `[1,0,0x401,3]` and schedule `[4,0x40000000,0,1,3,1]`. The pinned writer’s earliest-workgroup remainder rule gives the first extra block to rank 0. [Native source and artifact provenance](gfx1250-static-row26.md)

| Workgroup | DepthU64 range | Action |
| --- | --- | --- |
| 0 | `[0,2)` | Keep its partial in registers and consume ranks 1 and 2 in order. |
| 1 | `[2,3)` | Write FP32 plane at `AddressWS + 8192`, then publish `AddressFlags + 4`. |
| 2 | `[3,4)` | Write FP32 plane at `AddressWS + 16384`, then publish `AddressFlags + 8`. |

At `D(0,0)`, rank 0 produces `2^24`, rank 1 produces `-2^24`, and rank 2 produces `0.5`. FP32 addition in native rank order retains `0.5`, and alpha `0.5` gives the exact FP16 `0.25`. Consuming rank 2 first drops `0.5` at FP32 rounding and produces zero. This catches an order change that ordinary small-integer markers would miss.

## What the implementation reuses

The same launch layout and WMMA staging emit both static cases. The admission helper validates the launch’s worker count and base block count. The existing coalesced split plan provides the earliest-rank remainder assignment. The producer reuses wave32 workspace addressing and writes its rank’s existing plane. The owner reuses the wait, acquire, fold and reset path for each producer in rank order. The production increment adds 100 lines and removes 44 over five files.

| Proof | Device LTO off | Device LTO on |
| --- | --- | --- |
| Native output/workspace and ordered cancellation witness | Passed | Passed |
| Malformed `SKItersPerWG=3` rejected with unmapped data buffers | Passed | Passed |
| Correct note fields and launch geometry | 41/41, 216 bytes, wave32/WG128 | 41/41, 216 bytes, wave32/WG128 |
| Repeated assembly, ELF object and linked code object | Exact | Exact |
| Reported VGPRs / SGPRs | 150 / 47 | 148 / 44 |
| LDS / scratch bytes | 0 / 0 | 0 / 0 |

The ELF resource declarations describe the generated code. They do not measure hardware runtime. The native writer uses TDM and LDS, while this named LLVM variant uses the shared register-staging WMMA path. Catalog admission remains closed. Mixed whole/partial tiles, multiple output tiles and parity with the native tail/epilogue modes require separate evidence.

## Run the named check

```sh
generator-llvm-ordinary --emit-config k0-64x32-wmma32-static-three \
  --target gfx1250 --output row26-three.s
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj row26-three.s -o row26-three.o
ld.lld -shared --no-undefined row26-three.o -o row26-three.hsaco
TL_ROCJITSU_CHECK_BUFFERS=1 gfx1250_gemm_replay PROFILE row26-three.hsaco \
  tensilelite_stream_k_static_wmma_three --gfx1250-static-row26-three
```

The focused suite covers the one-wave profile and both StaticGrid
schedules. The layout, reduction and output remain covered by the existing
gfx1250 integration tests. Run `ctest -R '^llvm-k0-gfx1250-static'` for
the static cases. Both modes preserved 22 earlier gfx1250 and three
gfx950 assemblies byte for byte.
