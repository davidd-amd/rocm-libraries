# Original K0 split-K conversion helper for gfx90a

The original writer's `Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1`
helper compiled and linked for gfx90a. Reassembly and a second link
reproduced both files byte for byte. The linked image supplies the kernel
and descriptor symbols and preserves the five host argument slots.

| Offset | Bytes | Value |
| ---: | ---: | --- |
| 0 | 104 | By-value conversion struct |
| 104 | 4 | Batch mode |
| 108 | 4 | Batch padding |
| 112 | 8 | D byte offset |
| 120 | 8 | C byte offset |

Runtime-managed fields start at byte 128. The complete code object's
argument segment is 384 bytes. The split-workspace runner passes the
128-byte host packet and launches the original helper after checking both
GPU-written workspace planes. A mock verified the submitted packet and
receipt, and injecting a wrong conversion result blocked verification.
Actual gfx90a dispatch and end-to-end GPU correctness are still pending.

## Reproduce

Use the original writer capture from source revision
`72b46468583fbf282b8b207e756133547aefc3ad`. Extract only the unmodified
helper above out of the captured `Kernels.cpp`; use the captured
`Kernels.h` and the pinned writer's `Tensile/Source` includes. The helper
uses ROCm device libraries to resolve workitem queries. The ROCm 7.2.4
`rocm-device-libs` package used here was
`1.0.0.70204-93~24.04` with SHA-256
`78ed94b0732bfc3c0c6db7863eec777bb5d88c901d46c9f37ec925a2393dff89`.

With the pinned ROCm SDK, `writer_headers` referencing the pinned
`Tensile/Source` directory and the captured files in the current directory:

```sh
llvm="$ROCM_PATH/lib/llvm/bin"
"$llvm/amdclang++" -D__HIP_HCC_COMPAT_MODE__=1 -x hip \
  --offload-arch=gfx90a --offload-device-only --rocm-path="$ROCM_PATH" \
  -I "$writer_headers" -O3 -std=c++17 -S conversion.cpp -o conversion.s
"$llvm/llvm-mc" --triple=amdgcn-amd-amdhsa --mcpu=gfx90a --filetype=obj \
  conversion.s -o conversion.o
"$llvm/ld.lld" -shared --no-undefined conversion.o -o conversion.hsaco
"$llvm/llvm-readobj" --file-headers --notes --dyn-symbols conversion.hsaco
```

The verified code object SHA-256 is
`e6ba0effce04486542fc55d8923edf01f40678b3d3705a83f6d2267e1288f46b`.
This image is the isolated original-writer helper for the fixture.
