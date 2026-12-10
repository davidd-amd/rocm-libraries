# TL-22 product generator switch test

Run this fixture on the product revision under test. It uses the actual
`tensilelite-device-libraries` CMake target and its existing Python entry
point to build the captured gfx950 K0. It needs the ROCm toolchain and
Python code generator, and runs without a GPU.

## Inputs

Use the staged writer profile from the TL-22 incumbent capture (the RF-00b
CPU writer kit). The directory must contain:

- `replay-venv/bin/python`: CPython 3.12 with the captured rocisa wheel,
  TensileLite dependencies, and nanobind. Matching Python development
  headers must be installed on the host.
- `rocm-root/opt/rocm-7.2.4`: the staged ROCm SDK and LLVM tools.

Also install CMake and CTest 3.25.2 or later, Ninja, and the Ubuntu amd64
GCC 13 development toolchain under `/usr/lib/gcc/x86_64-linux-gnu/13`. The
recorded run used CMake and CTest 3.28.3. Set `TL_CMAKE` to an absolute
CMake path if the default `/usr/bin/cmake` is unsuitable; the script uses
CTest from the same directory.

The replay checks the staged rocisa, compiler, linker, and offload bundler
hashes. It reads the K0 GridBased YAML from the tested commit and checks its
digest before the build, then compiles the TL-19 artifact comparator from
the same checkout. The [incumbent assembly receipt](../../../scripts/tensilelite-refactor-replay/baselines/k0/receipt.json)
identifies the original writer, solution index 0, and UID `0uTnqMhRiMlj`.
The [worker fixture](incumbent-worker.json) records the 15 fields returned
by the real product library worker at incumbent pin
`e5f73a02845b4d3458fb4cf7c590de2e0357948c` with comments enabled. It was
captured by wrapping `processKernelSource` on the original CLI, recording
its result without changing the source passed to the assembler. Its
SHA-256 is `54d24f0348ce44589bbbbaa406c1c2109820123f4120806418b69de531a98d62`.

## Run

From the checkout root, pass the staged profile and a new absolute output
directory. The script records the Git commit and builds in fresh directories.

```sh
projects/hipblaslt/tensilelite/tests/product-switch/replay-switch.sh \
    "$writer_stage" "$output"
```

This registers and runs `codegen-product-switch` separately in the default
OFF, ON, and rollback OFF builds. The three JUnit reports are
`reports/off.xml`, `reports/on.xml`, and `reports/rollback_off.xml` under
the output directory. To rerun one comparison after a completed replay:

```sh
ctest --test-dir "$output/runs/on2" -R '^codegen-product-switch$' \
    --no-tests=error --output-on-failure
```

Each CTest checks the configured mode and actual build outputs. ON also
checks repeatability with a fresh build, assembly parity with comments
disabled, the complete worker results, the same-UID near miss with changed
logic bytes, and an admitted native failure that must reach the caller.
The raw assembly, linked GEMM, conversion helper, and generated shard are
checked against the incumbent. The reports' build directories each contain
a `receipt.json` which identifies the tested outputs.

After the ON checks pass, the script rebuilds with the flag explicitly OFF
in `runs/rollback2`. It runs `codegen-rollback` there to check the OFF,
ON, and restored providers and compare the outputs with the incumbent
reference. The named check records `reports/rollback.xml` and
`runs/rollback2/rollback-receipt.json`. The local replay can demonstrate
the restore on this fixture; the release owner sets and accepts the
production validation cycles separately.

## Reuse the native outputs

Give the [split host fixture](../product-split/README.md) the ON build
directory `$output/runs/on2` and its `build.log`. Use the same Git commit
reported in `$output/product-revision.txt`.

| Evidence | Relative path in the replay output |
| --- | --- |
| Actual native selection | `runs/on2/build.log`, line beginning `[codegen] provider=native` |
| Staged assembly | `runs/on2/Tensile/build_tmp/TENSILE/assembly/*.s` |
| Raw linked GEMM code object | `runs/on2/Tensile/build_tmp/TENSILE/assembly/*ID75a0_gfx950.co.raw` |
| Generated library shard | `runs/on2/Tensile/library/gfx950/*ID75a0_gfx950.dat.zlib` |
| Conversion helper | `runs/on2/Tensile/library/gfx950/Kernels.so-000-gfx950.hsaco` |
| ON worker record | `workers/on/worker.json` |
