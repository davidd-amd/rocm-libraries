# Standalone TensileLite code generator

This project contains the checkpoint compute probes and their C++20 builders.
Configure it directly to build the `generator` CLI. The hipBLASLt build does
not configure this project.

```sh
build=build/tensilelite-codegen
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build"
cmake --build "$build" --parallel 4
"$build/generator" --emit-compute-probe "$build/compute.s"
```

## Reproduce the CPU checkpoint

Use CMake and CTest 3.28 or newer for the checkpoint commands below. Enable
tests and point CMake at the pinned planning fixtures. Use separate
build directories for GCC 14 and Clang 20. Set `compiler`, `llvm_mc` and
`llvm_readobj` to the absolute paths of the pinned compiler and LLVM 20.1.2
executables. Set `snapshot` to the absolute path of the planning checkout.

```sh
prototype="$snapshot/reports/tensilelite-rearchitecture/prototypes"
issues="$snapshot/issues/tensilelite-kernel-emission"
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DCMAKE_CXX_COMPILER="$compiler" -DBUILD_TESTING=ON \
  -DTL_LLVM_MC="$llvm_mc" -DTL_LLVM_READOBJ="$llvm_readobj" \
  -DTL_K0_SPAN_MAP="$issues/k0-span-map.json" \
  -DTL_K0_SPAN_VALIDATOR="$issues/check-k0-span-map.py" \
  -DTL_K0_REFERENCE_ASSEMBLY="$prototype/gfx950-codegen/run/K0/kernel.s" \
  -DTL_PROBE_REFERENCE_DIR="$prototype/gfx950-kernel-design/kernel-emission/regions/descriptor/native-results"
cmake --build "$build" --parallel 4
ctest --test-dir "$build" -R '^codegen-sibling-checkpoint$' --no-tests=error \
  --output-on-failure --output-junit "$build/ctest.xml"
```

The selected checkpoint runs the 26 native tests and verifies the hashes of
all 18 generated gfx950 probe files under `$build/probes`. Use the documented
compiler and fixture identities from the native handoff for acceptance.
Configure with `-DTL_ENABLE_ASSEMBLY_CHECKS=OFF` for work without the assembler;
this configuration does not register the checkpoint.
