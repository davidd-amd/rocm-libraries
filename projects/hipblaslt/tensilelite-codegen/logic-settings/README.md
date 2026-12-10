# K0 logic settings

TL-25 reads the mapping YAML used by K0 and resolves the selected solution's
workgroup shape, wave size, and global split count. The three settings use
explicit solution values, then file defaults, then supplied global defaults.
The target capabilities resolve automatic wave size and reject unsupported
values. A small launch summary consumes the resulting plain settings.

`read_logic` uses PyYAML. `resolve_settings` accepts plain data and requires
neither YAML nor the legacy generator. This slice covers solution index 0 in
the pinned product mapping format. The incumbent loader remains in use for
all product calls and other logic formats.

## Verify and reproduce

Use a standalone test build with `BUILD_TESTING=ON` and a Python interpreter
that has PyYAML. The `logic-settings-contract` test reads the original K0 YAML,
verifies its digest, and compares the result with `k0-settings-oracle.json`.
It also checks defaults and invalid values without loading the legacy solution
or running a compiler.

```sh
ctest --test-dir "$build" -R '^logic-settings-contract$' --no-tests=error --output-on-failure
```

To regenerate the oracle, use the original product checkout at
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`, its Python environment with rocisa,
and AMD Clang from ROCm 7.2.4 on PATH. Set `slice` to this directory and `k0` to
the product file `gfx950_Cijk_Alik_Bjlk_HSS_BH_Bias_AH_SAV.yaml` (use the same
path as in [CMakeLists.txt](CMakeLists.txt)). Set `pkg` to
`projects/hipblaslt/tensilelite` in the pinned checkout. Set `python` to that
environment's interpreter and `oracle` to a fresh temporary file, then run:

```sh
tests="$pkg/tensilelite/Tests"
PYTHONPATH="$pkg:$tests:$tests/unit/characterization/_codegen" \
  "$python" -B "$slice/capture_k0.py" "$k0" > "$oracle"
cmp "$oracle" "$slice/k0-settings-oracle.json"
```
