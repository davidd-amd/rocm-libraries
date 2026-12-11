# TensileLite K0 code generation

This standalone CMake project builds the gfx950 K0 generator and C++ probes. Use GCC or Clang with C++20 support. The CPU assembly checks use LLVM 20.1.2 `llvm-mc` and `llvm-readobj`. The tests read K0 and the shared batch inputs from `tests/fixtures/`.

From a ROCm Libraries checkout, configure an out-of-tree build and run the tests.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B /tmp/tensilelite-codegen-build -DBUILD_TESTING=ON
cmake --build /tmp/tensilelite-codegen-build
ctest --test-dir /tmp/tensilelite-codegen-build --no-tests=error --output-on-failure
```

Pass `-DTL_LLVM_MC=/path/to/llvm-mc` and `-DTL_LLVM_READOBJ=/path/to/llvm-readobj` when the pinned tools are outside the search path. CTest's `codegen-sibling-checkpoint` compares eighteen generated assembly and object files with the hashes for the configured compiler. It also verifies the saved input fixture hashes and records the product revision when the sibling project is clean.

Generate and assemble the complete K0 GEMM in a fresh directory. `--emit-k0` selects solution zero from the pinned K0 request. It writes one assembly file and refuses to replace an existing output.

```sh
build=/tmp/tensilelite-codegen-build
out=$(mktemp -d)
"$build/generator" --emit-k0 "$out/kernel.s"
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$out/kernel.s" -o "$out/kernel.o"
ctest --test-dir "$build" -R '^k0-(composition|repeatability)$' --no-tests=error --output-on-failure
```

`k0-composition` checks the region order, descriptor, argument metadata and assembled object. `k0-repeatability` compares assembly and validation artifacts across three fresh CLI processes and three generations in one process.

The developer probes use `--emit-compute-probe OUTPUT` and `--emit-batched-compute-probe OUTPUT`.
