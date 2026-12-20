# Thirty gfx942 grouped K/K solutions from one shared builder

The pinned grouped catalog accepts 295 rows, up from 265. The 30 added rows cover five tile shapes, three reduction depths and two C/D formats. Each selects the same LLVM grouped launch, operand staging, MFMA reduction and output builders through a typed request. The change adds no new kernel lowering.

## Source and launch contract

The added rows come from `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. HSS uses FP32 C and D. HHS uses FP16 C and D. Both use FP16 A and B contiguous along K, FP32 accumulation, D bias, alpha-vector scaling and activation. Each source file contains one row per cell in this table.

| Tile | Workgroup | DepthU 32 row, native A/B read widths | DepthU 64 row, native A/B read widths | DepthU 128 row, native A/B read widths |
| --- | --- | --- | --- | --- |
| 16×16 | `[16,4,1]` | 0, 4/4 | 26, 8/8 | 52, 8/8 |
| 32×16 | `[32,4,1]` | 1, 4/4 | 27, 8/8 | 53, 8/8 |
| 64×16 | `[64,4,1]` | 2, 4/2 | 28, 8/4 | 54, 8/8 |
| 32×32 | `[32,8,1]` | 3, 4/4 | 29, 8/8 | 55, 8/8 |
| 16×64 | `[16,16,1]` | 6, 2/4 | 32, 4/8 | 57, 8/8 |

Admission verifies the exact YAML source and row identity, both operand axes, matching MFMA16 wave64 tile and workgroup, PGR2, GSU1, LocalSplitU1, WGM1/XCC1, zero stagger, scalar stores, `SourceSwap=false`, and the absent raw accumulation field. It also verifies each source’s A/B read widths. These widths identify the native solution. The LLVM request retains its existing scalar staging. The full v3 launch uses 29 fields in 144 kernarg bytes with 124-byte packed records or 196-byte external records. The 104-byte compact route remains rejected for these rows.

Exact source row UIDs and rejected follow-up cases are listed in [the scoped census](gfx942-k1-kk-verified-scope.tsv). Separate work remains for 47 FP16 aliases (30 `SourceSwap=true` with absent raw accumulation, 17 explicit `MultipleBuffer`), three FP16 cases with other host schedules, 16 BF16 type/epilogue cases, and three BF16 cases with other host schedules. BBS row 1958 was already accepted.

## Evidence

- All 30 native kernels were rebuilt from writer `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Each native image matched the LLVM image’s v3 argument names, types, offsets, sizes, alignment, wave size and workgroup size in both LTO builds.
- Both packed and external routes passed rocJitsu replay against the CPU GEMM oracle on asymmetric dimensions, distinct A and B strides, mixed epilogues and K tails. Each LTO build checked 222,768 D values and 60,024 padding slots over 30 rows. A deliberate shifted-A address was rejected for each route. All originals and generated images passed ordinary allocation bounds.
- The LLVM path emitted 30 distinct linked kernels per LTO mode. For each variant, repeated assembly, object and HSACO bytes matched. The 16×16 DepthU32 HSS output also matches the existing generic request with `--operand-layout b-k`. For HHS, the typed request corrects the two C/D metadata entries from `f32` to `f16`. The generic deeper K/K aliases and other existing failed profiles retain their prior behavior.
- Across the 16,659 catalog solutions in 22 pinned files, the inspector changes exactly these 30 entries from rejected to accepted. Every other inspector record matches its prior value in both modes. The focused fixtures assemble all 30 and check the source CLI, named CLI, unchanged rejection paths and wrong-layout guards.
- All 530 previous row/LTO outputs retain their exact saved assembly hashes. Across the same before-and-after generators, 14 named K0, K1 and 16×16 controls emit identical assembly, and four unsupported target/configuration pairs give the same refusal. [Previous assembly hashes](gfx942-k1-kk-wgm8-prior-assembly.tsv) · [New assembly hashes](gfx942-k1-kk-new-assembly.tsv) · [Named controls](gfx942-k1-kk-named-controls.tsv)

[Native and LLVM replay, resource, and binary receipts](gfx942-k1-kk-proof.tsv). Timing and correctness on physical GPU hardware remain to be measured.

## Reproduction

Use host Clang 20.1.2 and the ROCm 7.2.4 AMD LLVM toolchain at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The scratch `capture.sh rest` command recaptures the 24 originals beyond the six representative rows. `check-proof.py` replays the captured originals, builds both LTO variants and compares their ABI and CPU results. `verify-focused.py` runs the new production selector checks against the two incrementally linked generators. `verify-catalog.py` compares each pinned inspector record and re-emits the old and added catalog entries.

The C++ path uses `app::k1_mfma16_configuration` through the common full-launch request factory, with both `operand_layout` axes set to `contiguous_axis::reduction`. The output is one full assembly kernel using the existing LLVM stages. The public CLI can select a pinned row or its equivalent named config. For example, 32×32 HHS DepthU64 is row 29.

```bash
generator-llvm-ordinary --emit-k1-yaml "$pinned_hhs_catalog" --output selected.s \
  --launch-abi standalone-v3 --solution-index 29
generator-llvm-ordinary --emit-config k1-32x32-mfma16-hhs-k-k \
  --target gfx942 --output named.s --depth-u 64
cmp selected.s named.s
```
