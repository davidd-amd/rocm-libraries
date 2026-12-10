# Native K0 split host test

The test checks the host launch records for the captured gfx950 K0 matrix
multiplication. It reads the device library shard from the native generator
build, retrieves solution index 0, and calls `ContractionSolution::solve` with
split counts 1 and 2. A link guard aborts calls to HIP device discovery, loading and launch APIs.
The fixture needs the ROCm compiler and libraries but can run on a CPU host.

The expected records come from the incumbent product writer at
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Split one produces one GEMM launch
with 172 argument bytes and no workspace. Split two produces the GEMM and
then the conversion launch, with 172 and 128 argument bytes respectively and
32,768 workspace bytes. The test checks the order and every launch field. It
also checks the exact conversion binary and its protected function and
descriptor symbols.

Use the same checkout for the device and host builds. Build the captured K0
logic with `TENSILELITE_ENABLE_NEW_CODEGEN=ON`,
`TENSILELITE_ENABLE_ASM_COMMENTS=ON` and `TENSILELITE_KEEP_BUILD_TMP=ON`. Save
the initial `tensilelite-device-libraries` build log. The test reads that log
and the generated artifacts to verify that the native path emitted K0 and
that its assembly, installed kernel, library shard and conversion binary
match the incumbent capture. Replay the exact artifact checks with the
ROCm 7.2.4 toolchain used for the capture.

Configure the host fixture with the ROCm and MessagePack dependency paths
you use to build the TensileLite host. For example, from the repository root:

```sh
cmake -S projects/hipblaslt/tensilelite/tests/product-split -B "$host_build" \
  -DCMAKE_PREFIX_PATH="$rocm_prefix;$rocm_cmake_prefix" \
  -DCMAKE_C_COMPILER="$rocm_prefix/lib/llvm/bin/amdclang" \
  -DCMAKE_CXX_COMPILER="$rocm_prefix/lib/llvm/bin/amdclang++" \
  -DROCM_PATH="$rocm_prefix" \
  -DTL22_NATIVE_BUILD="$native_device_build" \
  -DTL22_NATIVE_LOG="$native_device_build/build.log"
cmake --build "$host_build" --target codegen-k0-split-host-fixture
ctest --test-dir "$host_build" -R '^codegen-k0-split-host$' --no-tests=error --output-on-failure
```

A passing run writes `codegen-k0-split-host.json` with both invocation
records, the native provider selection, and the artifact hashes.
