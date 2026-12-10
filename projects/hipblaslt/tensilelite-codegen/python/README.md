# TensileLite Python probe binding

This private package calls the standalone C++ compute probe. It accepts
`compute` and `batched-compute` for gfx950 with 64 lanes per wave. The
request identifies the probe, target, and wave size. The result owns the
assembly bytes, exported symbol, ordered launch argument layout, and
resource counts. It also lists source units, their dependencies, and
diagnostics. Both probes return one assembly unit and have no helper or
dependency. An invalid request raises an exception with the field name and
reason.

```python
from tensilelite_codegen_probe import GenerationRequest, generate

result = generate(GenerationRequest(probe="compute"))
assert result.symbol == "native_mfma_normal_probe_not_k0"
assert result.argument_layout.segment_bytes == 176
assembly = result.units[0].text
```

Use [example.py](example.py) from an environment containing the installed
package. The existing C++ builder and renderer supply every assembly byte.
The package owns its own namespace and extension, following the native
extension packaging pattern used by rocisa.

## Existing library worker

At the TL-20 product revision, `tensilelite/create_library/run.py:471` defines
`processKernelSource(writer, data, outOptions, splitGSU, kernel, compress)`.
It installs the rocisa context, hydrates the solution, and calls
`_emitKernel`. That function checks the backend, determines the file base,
calls `getSourceFileString` and `getHeaderFileString`, and optionally
compresses the source.

The direct result is the 15-field `KernelCodeGenResult` defined at line 245:
`err`, `src`, `header`, `name`, `targetObjFilename`, `isa`,
`wavefrontSize`, `cuoccupancy`, `pgr`, `mathclk`, `customKernelDef`,
`ldsNumBytes`, `loopIters`, `subtileUnitScaleVgpr`, and `ldsOffsetBias`.
`writeAssembly` at line 699 stops on a nonzero `err`. The library build
worker writes and assembles the source, then returns `src` and `header` as
`None` at line 1159.

`worker.generate_for_worker` takes a successful worker metadata record
from its caller and returns the same record type with the generated source.
It accepts the caller's compressor and preserves the header, file base,
object group, and all other facts. The test reads the exact incumbent field
order from the pinned source and uses synthetic facts to check the mapping
without loading the writer. Production-only facts and the real selector are
inputs to the TL-22 product work. In particular, the probe symbol does not
stand in for a product file base.

## Build and test

Use the [standalone test setup](../README.md#reproduce-the-cpu-checkpoint) and
add `-DTL_ENABLE_PYTHON_BINDING=ON`,
`-DPython_EXECUTABLE=/path/to/python`, and
`-Dnanobind_DIR=/path/to/nanobind/cmake` to the configure command. The
interpreter's development headers are required. After building:

```sh
ctest --test-dir "$build" -R '^codegen-python-binding$' --no-tests=error \
  --output-on-failure
```

The test installs the package in a temporary prefix. It compares its
imported extension's result to the direct C++ executable, verifies all
33 argument fields and all resource facts, and checks malformed requests.
The standalone project builds without Python development headers when
`TL_ENABLE_PYTHON_BINDING` is OFF.

## Build a wheel from the product checkout

In a Python environment with the versions in `pyproject.toml` installed,
run from the standalone project's directory:

```sh
python -m pip wheel --no-deps --no-index --no-build-isolation \
  --wheel-dir "$wheel_dir" python/
python -m pip install --no-deps --no-index "$wheel"
python /path/to/tensilelite-codegen/python/example.py
```

The wheel build uses the parent C++ source tree. The tested package profile
is CPython 3.12 on Linux x86-64. A source distribution, editable install,
and other ABI profiles need their own verification.
