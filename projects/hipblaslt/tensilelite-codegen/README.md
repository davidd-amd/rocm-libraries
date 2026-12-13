# Standalone TensileLite code generator

This project contains the pinned gfx950 K0 generator and the C++20 compute probes.
Configure it directly to build the `generator` CLI. The hipBLASLt build does
not configure this project.

Use `snake_case` for C++ names owned by this project, including types such as
`register_role` and `kernel_configuration`, and enum values such as
`argument_form::pointer_array`. Keep spellings required by external libraries,
the pinned host fixture, and emitted assembly.

```sh
build=build/tensilelite-codegen
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build"
cmake --build "$build" --parallel 4
"$build/generator" --emit-k0 "$build/kernel.s"
"$build/generator" --emit-compute-probe "$build/compute.s"
```

The K0 command selects the captured solution 0 with a 64-lane wavefront and
writes one GEMM assembly file. It requires a new output path. The original
host still owns the separate output conversion used for split K. The tests
assemble `kernel.o` as a validation artifact.

## Reproduce the CPU checkpoint

Use CMake and CTest 3.28 or newer and an installed Catch2 3 package for the
checkpoint commands below. Enable tests and point CMake at the pinned planning
fixtures. Set `catch2_dir` to the directory containing `Catch2Config.cmake`.
Use separate build directories for GCC 14 and Clang 20. Set `compiler`, `llvm_mc` and
`llvm_readobj` to the absolute paths of the pinned compiler and LLVM 20.1.2
executables. Set `snapshot` to the absolute path of the planning checkout.

```sh
prototype="$snapshot/reports/tensilelite-rearchitecture/prototypes"
issues="$snapshot/issues/tensilelite-kernel-emission"
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DCMAKE_CXX_COMPILER="$compiler" -DBUILD_TESTING=ON \
  -DCatch2_DIR="$catch2_dir" \
  -DTL_LLVM_MC="$llvm_mc" -DTL_LLVM_READOBJ="$llvm_readobj" \
  -DTL_K0_SPAN_MAP="$issues/k0-span-map.json" \
  -DTL_K0_SPAN_VALIDATOR="$issues/check-k0-span-map.py" \
  -DTL_K0_REFERENCE_ASSEMBLY="$prototype/gfx950-codegen/run/K0/kernel.s" \
  -DTL_K0_REQUEST_YAML="$snapshot/harness/f1-preservation/corpus/logic/gfx950/gfx950/GridBased/gfx950_Cijk_Alik_Bjlk_HSS_BH_Bias_AH_SAV.yaml" \
  -DTL_K0_GENERATOR_REVISION="$(git rev-parse HEAD)" \
  -DTL_PROBE_REFERENCE_DIR="$prototype/gfx950-kernel-design/kernel-emission/regions/descriptor/native-results"
cmake --build "$build" --parallel 4
ctest --test-dir "$build" -R '^codegen-sibling-checkpoint$' --no-tests=error \
  --output-on-failure --output-junit "$build/ctest.xml"
```

The selected checkpoint runs the native checks and verifies the hashes of all
18 generated gfx950 probe files under `$build/probes`. Use the documented
compiler and fixture identities from the native handoff for acceptance.
Configure with `-DTL_ENABLE_ASSEMBLY_CHECKS=OFF` for work without the assembler;
this configuration does not register the checkpoint.

Run the C++ unit suites with:

```sh
ctest --test-dir "$build" -L unit --no-tests=error --output-on-failure
"$build/register-allocation-test" --list-tests
```

CTest keeps the suite names and the `unit` label. Catch2 names and reports each
case inside a suite; pass a case name or tag to the executable to run it
directly. A generator build with `BUILD_TESTING=OFF` does not require Catch2.

## Verify the complete K0 generator

With CPU assembly checks enabled:

```sh
ctest --test-dir "$build" -L integration -R '^k0-(composition|repeatability)$' \
  --no-tests=error --output-on-failure
```

The composition check confirms the 53 ordered regions, the 33 launch fields,
and a valid gfx950 object. Repeatability compares the artifact names and
bytes across three calls in one process and three fresh CLI runs. Both tests
save the source, objects, and reports in fresh subdirectories of the build.

The full parity check compares the generated `kernel.s` with the pinned K0
file without normalization. It also checks that changed, missing and extra
bytes fail at the expected offset. Supply `-DTL_K0_GENERATOR_REVISION` with
the full local Git commit ID when configuring this check.

```sh
ctest --test-dir "$build" -L integration -R '^k0-exact-parity$' --no-tests=error --output-on-failure
```

## Check repeatability

Run the in-memory test and fresh-process test after building with the settings
above:

```sh
ctest --test-dir "$build" -L unit -R '^primitive-repeatability$' \
  --no-tests=error --output-on-failure
ctest --test-dir "$build" -L integration -R '^probe-repeatability$' \
  --no-tests=error --output-on-failure
```

The integration test invokes both compute probe commands in three fresh runs,
in different directories. It compares every relative artifact name and byte,
including the emitted descriptor and metadata, object when enabled, and
captured process streams. It also checks the first run against the pinned
TL-20 hashes. Each attempt has a separate directory under
`$build/repeatability` with a `receipt.json`, recorded command and tool
identities, SHA-256 manifests, and copies of the four rejected mutations.

Use `"$build/compare-artifacts" EXPECTED_DIRECTORY ACTUAL_DIRECTORY` to check
another pair of artifact trees. It returns 0 for identical trees, 1 with the
first missing or added name or first changed byte for different trees, and 2 if
it cannot read or compare the inputs. Byte offsets are zero based.

## Compare reference assembly spans

`render_reference_assembly` in `reference-assembly.hpp` writes the sections
in the order supplied by its caller. The caller also supplies the backing
register ranges for symbolic operands, immediate formats and comments.
Keep borrowed names and label comments alive through rendering. Instruction
comments and standalone comments own their text. The function checks that each
named operand refers to the same register as the instruction.

```sh
ctest --test-dir "$build" -L unit -R '^reference-renderer-test$' --no-tests=error --output-on-failure
ctest --test-dir "$build" -L integration -R '^reference-renderer-probe$' --no-tests=error --output-on-failure
```

The first test renders synthetic instructions and changes the declaration
order. The second constructs the eight TL-14d spans in a CPU fixture and
compares them with the corresponding intervals in the saved K0 assembly.
The fixture receives only its output directory. The comparison script reads
the reference and retains both sets under `reference-renderer/` in the build.

## Check K0 entry

```sh
ctest --test-dir "$build" -L unit -R '^kernel-entry-test$' --no-tests=error --output-on-failure
ctest --test-dir "$build" -L integration -R '^kernel-entry-probe$' --no-tests=error --output-on-failure
```

The unit test models the legacy and preload paths for each of the four
argument forms. The probe compares the three owned K0 assembly spans and,
when assembly checks are enabled, assembles the emitted entry to verify the
legacy branch and the firmware preload address. CMake looks for
`llvm-objdump` next to `TL_LLVM_MC`; set `-DTL_LLVM_OBJDUMP=/path/to/llvm-objdump`
if needed. The probe keeps its artifacts under `kernel-entry/` in the build.

For the grouped gfx950 K1 reference, run `generator --emit-config k1 --output <new-file>`.
The fixed K0 request also accepts `--emit-config k0 --output <new-file>`.
Set `TL_K1_REFERENCE_DIR` to the planning snapshot's `sessions/TL-16-k1-reference`
directory to register `k1-exact-parity` and `k0-k1-repeatability`. Run these
with the existing CPU assembly checks enabled.
