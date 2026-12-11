# TensileLite code-generation probes

This standalone CMake project builds C++ probes for gfx950 kernel generation. Use GCC or Clang with C++20 support. The CPU assembly checks use LLVM 20.1.2 `llvm-mc` and `llvm-readobj`. The build reads the saved K0 assembly and the shared batch inputs from `tests/fixtures/`.

From a ROCm Libraries checkout, configure an out-of-tree build and run the tests.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B /tmp/tensilelite-codegen-build -DBUILD_TESTING=ON
cmake --build /tmp/tensilelite-codegen-build
ctest --test-dir /tmp/tensilelite-codegen-build --no-tests=error --output-on-failure
```

Pass `-DTL_LLVM_MC=/path/to/llvm-mc` and `-DTL_LLVM_READOBJ=/path/to/llvm-readobj` when the pinned tools are outside the search path. CTest's `codegen-sibling-checkpoint` compares eighteen generated assembly and object files with the hashes for the configured compiler. It also verifies the saved input fixture hashes and records the product revision when the sibling project is clean.

The `generator` executable accepts `--emit-compute-probe OUTPUT` and `--emit-batched-compute-probe OUTPUT`. Give it a fresh output path.
