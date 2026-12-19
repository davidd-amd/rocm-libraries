# gfx90a grouped catalog selection

**One real row qualifies for reuse.** On gfx90a, row 2 of the 110CU GridBased
`aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml` selects
`k1-32x32-mfma16 --target gfx90a --operand-layout b-k`. Both operands are
K-contiguous. Input is FP16 and accumulation and output are FP32. The updated
inspector admits one of 2,200 rows across the 16 pinned aldebaran catalogs
that declare grouped GEMM.

| Geometric matches | Rows | Result |
| --- | ---: | --- |
| HSS, full epilogue, K/K | 1 | Exact 29 argument fields, 144 bytes, and both launch routes pass |
| HSS, full epilogue, A free | 2 | The third packed replay reaches a writer load outside the uploaded operand buffers |
| HHS, full epilogue | 3 | Writer D and C metadata types are FP16 at byte offsets 72 and 80, while LLVM declares FP32 |
| HSS or HHS, without bias and activation | 6 | Writer emits a 104-byte packet with 22 fields |

The YAML-selected assembly, object and linked code object match the named
request byte for byte in each device LTO mode. Each selected image and the
original writer pass 12 raw CPU replay launches across the packed and
external argument routes, including the 129-record and sparse cases.
Each rejects the four intentionally wrong A-address or missing-bias
controls as expected. Replay output is byte-identical for all three
images. All four focused gfx90a and gfx942 K1 CTests pass in each mode.

The original and LLVM kernels describe the same launch packet. Their
dispatch descriptors differ. The writer puts zero in the descriptor
kernarg size while the note declares 144, and it configures 11 preloaded
dwords and 13 user SGPRs. LLVM writes 144 directly and configures 10
preloaded dwords and 16 user SGPRs. Each image uses its own descriptor.
The pinned host's grouped invocation chooses HBM or USERARGS in
`generateSingleCallGroupedGemm`. The CPU replay sends both launch forms.
GPU runtime and automatic host-side catalog selection were outside this
check.

Source catalogs are from ROCm Libraries
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The writer harness is from
`72b46468583fbf282b8b207e756133547aefc3ad`, with the retained native
rocisa extension built from `507324fffa540b53e9e2d4da45ddce57742c5417`.
The device toolchain is pinned ROCm 7.2.4 LLVM. Original emission preserves
the selected solution and its YAML defaults and removes the unrelated
tuning table.

[Original writer comparisons](gfx90a-k1-writer-vs-llvm.tsv) · [Catalog hashes and counts](k1-gfx90a-catalog-source-scope.tsv) · [Integrated artifact hashes](dynamic-stream-k-and-gfx90a-k1.tsv)
