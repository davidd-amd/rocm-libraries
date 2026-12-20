# gfx1250 Equality row 30 can be generated from the pinned YAML

The standalone LLVM generator now accepts Equality solution 30 with
Grid256. The exact YAML launch produces the same assembly, relocatable
ELF, and linked code object as the verified named request in each LTO
mode. Grid85 and Grid128 still select row 39 through the same typed
route table.

| Exact solution | M × N × batches × K | Grid | LLVM request | Workspace |
| --- | --- | ---: | ---: | ---: |
| 30, UID `0uZr0wJElzbp` | 128 × 24 × 128 × 64 | 256 | 48 | 0 bytes |
| 39, UID `0uZr0wJGaNrA` | 64 × 24 × 128 × 192 | 85 | 44 | 696,320 bytes |
| 39, UID `0uZr0wJGaNrA` | 64 × 24 × 128 × 192 | 128 | 45 | 0 bytes |

The parser verifies the full catalog digest, the gfx1250 96-CU
Equality identity, `IndexOrder [2,3,0,1]`, and a unique ExactLogic
mapping from the four problem sizes to the selected solution and UID.
The CLI requires the caller's grid and explicit `standalone-v3-216`
launch ABI. The existing host policy chooses the grid from the problem
and offered workspace; the CLI uses the supplied choice.

The source catalog is
`gfx1250_Cijk_Ailk_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml`
at ROCm/rocm-libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`,
under the gfx1250 96-CU Equality directory. Its SHA-256 is
`f89e07dd4778c2b8ae534165def6e39af8ff47ec0491ebe6859844b7a049b567`.
[Row 30 native evidence](/tmp/tl-gfx1250-row30-impl.fHavXj/row30-implementation.md) ·
[Row 39 host and artifact evidence](/tmp/tl20-product.CdL9kK/product/projects/hipblaslt/tensilelite-codegen/bench/results/llvm-coverage-20261219/gfx1250-static-row39-yaml.md)

## Reproduce

```sh
"$GENERATOR" --inspect-k0-yaml "$CATALOG" --static-grid 256
"$GENERATOR" --emit-k0-yaml "$CATALOG" --target gfx1250 --output row30.s \
  --solution-index 30 --launch-abi standalone-v3-216 --static-grid 256
"$GENERATOR" --emit-config k0-128x24-wmma32-static-row30-grid256-compact \
  --target gfx1250 --output row30-named.s
cmp row30.s row30-named.s
```

Set `TL_GFX1250_EQUALITY_CATALOG` to the pinned input when configuring
the LLVM 22 SDK and LDS pilot build. Run the focused test in each
device LTO configuration. The native replay can share this test
selection when the runner, simulator model and pinned images are set.

```sh
ctest --test-dir "$BUILD" \
  -R '^llvm-k0-gfx1250-static-(equality-yaml|row30(-rocjitsu)?|row39-grid(85|128)-compact-rocjitsu)$' \
  --no-tests=error --output-on-failure
```

The test pins the inspector report to 1 accepted and 120 rejected
solutions per grid. Its 20 rejection cases include row 30 with 85/128,
row 39 with 256, neighboring source rows, missing and wrong explicit
ABI, unsupported grids, incompatible target and tuning overrides,
and mutations to the pinned UID, exact problem size and catalog
identity. Each returned failure before an output file appeared.

Both LTO modes passed all five selected CTests. Replaying the YAML-generated
images directly matched the pinned native argument layouts and all 393,216
row 30 or 196,608 row 39 D cells per case. Grid85 also matched 116,736 FP32
peer workspace values and reset flags. The four row 39 linked hashes match
the previously accepted results. GPU timing remains pending.

[Apply-checked patch](../../../app/k0-yaml.cpp) ·
[CTest without LTO](gfx1250-static-row30-row39-yaml.tsv) · [CTest with LTO](gfx1250-static-row30-row39-yaml.tsv) ·
[Native replay and code object hashes](gfx1250-static-row30-row39-yaml.tsv)
