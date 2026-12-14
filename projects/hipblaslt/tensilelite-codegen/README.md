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

## Isolated Catch2 checks for each C++ ticket

Write the isolated tests before using application or parity checks as evidence
for the change. A case tagged `[isolated-unit]` calls one production component
and checks an observable result against an independent expectation. Use a
typical input, the relevant valid limits, and the first rejected value when
the component accepts invalid input. Check the resulting error or output and
any state the operation promises to preserve. Use named Catch2 sections for
different behavior and named data rows for variations of one behavior.

To run one component's isolated cases:

```sh
"$build/register-allocation-test" '[isolated-unit]~[integration]'
```

Run the complete isolated suite with:

```sh
ctest --test-dir "$build" -L '^unit$' --no-tests=error --output-on-failure
```

CTest selects only the `[isolated-unit]` cases. It registers the
`[integration]` cases separately, and invokes applications directly or
through CMake or Python checks. Run those with `-L '^integration$'` after
the unit lane. Their results are separate evidence.

For changed-line coverage, configure a separate GCC build as above with
`-DTL_ENABLE_UNIT_COVERAGE=ON` and Ninja or Makefiles. Use the `gcov` from
that GCC installation.
You can set `-DTL_ENABLE_ASSEMBLY_CHECKS=OFF` for a build used only by this
check.
Run from the checkout root and pass the commit immediately before the ticket:

```sh
python3 projects/hipblaslt/tensilelite-codegen/check-unit-coverage.py \
  --build-dir "$build" --base "$ticket_base" --gcov "$gcov"
```

The check builds the current checkout, verifies the CTest unit selections,
and collects fresh counters from just those Catch2 runs. It reports added
library lines with no unit hit and lists additions GCC did not map.
CMake records which sources belong to application entry points, whole
generator composition, and test support. The report lists those additions
separately. A reusable component under `app/` remains in library scope.
They may be declarations, code checked by `static_assert`, or behavior the
compiler did not emit. Review those additions before accepting the ticket.
The check includes untracked source before committing. A generator build
with `BUILD_TESTING=OFF` does not require Catch2.

Cover added executable library behavior with meaningful assertions. If a
unit test would require an unreachable internal state or disproportionate
fault injection, document the specific line and why the limitation applies.
Application, parity, and device runs cannot close a library gap.

Save narrow exceptions with the ticket and pass that file with
`--exceptions`. Each JSON entry requires a `path` relative to this
directory, `line`, `expected` (the exact source text), `kind`, `reason`,
and `evidence`. The kinds are `unreachable`, `fault-injection`, `compiler`,
and `non-executable`. Use the last kind for declarations without a runtime
counter. An exception remains a miss or an unmapped line in the report.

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

### Replay the ordinary 32×16 sibling

Set `s3_reference` to the retained TL-18 S3 reference directory containing
`32x16.yaml`, `32x16.s`, and `32x16.o`. Set `s3_llvm_mc` to the AMD LLVM 22
assembler from the original capture. Add these options to the CPU checkpoint
build above; the existing K0 and K1 checks keep their own assembler.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DTL_K0_32X16_REFERENCE_DIR="$s3_reference" -DTL_K0_32X16_LLVM_MC="$s3_llvm_mc"
cmake --build "$build" --target generator kernel-configuration-replay-fixture compare-artifacts --parallel 4
ctest --test-dir "$build" -L '^integration$' -R '^(k0-32x16-exact-parity|kernel-configuration-replay)$' \
  --no-tests=error --output-on-failure
```

CTest invokes the standalone CLI and compares the unmodified assembly and
gfx950 object with the retained reference. The replay fixture calls the
private ordinary profile selector and checks the launch ABI and worker
facts, including 128 threads, 7,424 bytes of LDS, and 456 clocks for the
unrolled loop. The exact parity test retains a receipt under
`$build/k0-32x16-exact-parity`. The installed product still admits only the
original K0 solution.

### Replay the controlled gfx942 K0 recipe

The `k0-gfx942` standalone profile runs the ordinary 32 × 32 × 32 FP16
recipe with inline activation and temporal D stores. Its target's LDS pool
leads to a six chunk grouped search and a different launch descriptor.
This replay uses a controlled incumbent fixture and is available through
the standalone generator. The installed product admission is still gfx950 K0.

Set `gfx942_reference` to the retained `inline-activation-temporal-d`
directory containing `HSS_BH_Bias.yaml`, `kernel.s`, and `kernel.o`. Use
the same pinned AMD LLVM 22 assembler as for the 32×16 replay.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DTL_K0_GFX942_REFERENCE_DIR="$gfx942_reference" -DTL_K0_GFX942_LLVM_MC="$s3_llvm_mc"
cmake --build "$build" --target generator compare-artifacts --parallel 4
ctest --test-dir "$build" -L '^integration$' -R '^k0-gfx942-exact-parity$' \
  --no-tests=error --output-on-failure
```

CTest compares the entire source and gfx942 object byte for byte and retains
a receipt under `$build/k0-gfx942-exact-parity`. The Catch2 unit checks cover
recipe selection, descriptor bindings, and register budgets separately.

The `k0-gfx942-nt-d` replay uses the same recipe with non-temporal D stores.
Set `TL_K0_GFX942_NT_REFERENCE_DIR` to the retained
`inline-activation-non-temporal-d` directory and run
`k0-gfx942-nt-d-exact-parity` with the same assembler. The incumbent capture
adds `nt` to the optimized, split workspace, and ordinary D stores. Unit
tests check these three emitters and verify that reads keep their original
cache settings.

### Replay the controlled gfx90a K0 recipe

`k0-gfx90a` uses the incumbent 32 × 32 × 32 FP16 characterization recipe
with inline activation. It uses scalar grouped search with a surplus
workgroup guard, legacy FP16 MFMA spelling, and gfx90a's activation
instruction timing. The standalone profile does not have a product ID.

Set `gfx90a_reference` to the retained `inline-activation` directory containing
`HSS.yaml`, `kernel.s`, and `kernel.o`.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DTL_K0_GFX90A_REFERENCE_DIR="$gfx90a_reference" -DTL_K0_GFX90A_LLVM_MC="$s3_llvm_mc"
cmake --build "$build" --target generator compare-artifacts --parallel 4
ctest --test-dir "$build" -L '^integration$' -R '^k0-gfx90a-exact-parity$' \
  --no-tests=error --output-on-failure
```

## Check repeatability

Run the comparator unit checks and both repeatability checks with the settings
above:

```sh
ctest --test-dir "$build" -L unit -R '^artifact-comparison-test$' \
  --no-tests=error --output-on-failure
ctest --test-dir "$build" -L integration -R '^(compute-probe-interleaving|probe-repeatability)$' \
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
