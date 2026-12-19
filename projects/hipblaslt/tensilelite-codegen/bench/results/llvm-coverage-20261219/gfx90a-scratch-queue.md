# gfx90a scratch-backed GEMM replay

The standard raw runner can now replay spill-heavy gfx90a kernels with an explicit queue option. The 256×128 HSS and HHS kernels match the CPU oracle and eight original writer captures with both device LTO settings. The default queue and the older named configurations retain their previous behavior. GPU performance remains unmeasured.

| Check | Result |
| --- | --- |
| One-wave scratch witness | The default synthetic queue round-trips 0 of 64 lane values. The provisioned queue round-trips all 64. |
| Resource limit | A code object requesting 257 private bytes per lane is refused. The fixture reserves 4 MiB for up to 256 wave64 slots of 256 bytes per lane. |
| 256×128 LLVM kernels | HSS and HHS each match 101,936 CPU GEMM cells and preserve 2,802 output padding slots in the aligned and beta-active edge/tail cases. |
| Original launch packet | All 26 argument metadata records, v3, 136-byte size, alignment, wave size and workgroup size match all eight original captures. |
| Existing configurations | 114 generated assemblies match the base commit byte for byte, including both non-spill MFMA32 tiles and all five gfx950 Stream-K forms. The two gfx90a MFMA32 non-spill tile logs match across the default and provisioned queues. |
| Linked resources | 59,392 bytes of LDS and 512 allocated vector registers. Private storage is 208 bytes per lane with device LTO off and 40 with it on for the pinned SDK. |

The original failure came from the synthetic queue leaving `s[0:3]` zero when the kernel requests a private-segment buffer. The provisioned queue initializes the gfx90a wave64 scratch descriptor through the simulator's runtime queue ABI. The LTO-off HSS load at PC `0x16df8` originally used the byte offset `0x8000`. Restoring the spilled A pointer through the provisioned queue changes that address to `0x108000`, inside A. Buffer checking stays on for both forms of replay.

## Reproduce

Build the shared `gfx1250_gemm_replay` runner and the standalone LLVM generator with the pinned ROCm LLVM SDK. Repeat these steps with device LTO off and on.

```bash
"$build/generator-llvm-ordinary" --emit-config k0-256x128-mfma-32x32x8-scratch \
  --target gfx90a --output "$out/kernel.s"
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj \
  "$out/kernel.s" -o "$out/kernel.o"
"$LLVM_BIN/ld.lld" -shared "$out/kernel.o" -o "$out/kernel.hsaco"
"$LLVM_BIN/llvm-readobj" --notes "$out/kernel.hsaco"
TL_ROCJITSU_CHECK_BUFFERS=1 TL_ROCJITSU_GFX90A_SCRATCH_QUEUE=1 \
  "$runner" "$profile" "$out/kernel.hsaco" "$symbol" --gfx90a-mfma-32x32x8 256 128
```

Use the symbol from the linked note. For HHS, append `-hhs` to both the configuration and replay mode. The usual 64×128 and 128×128 requests still use their existing names. `test_llvm_gfx90a_scratch.py` builds the witness and verifies both queues, repeated code-object bytes, the private allocation cap and the GEMM controls.

## Catalog coverage

The pinned 110CU Equality HSS and HHS `Ailk_Bljk` catalogs each contain four exact rows at indices 5, 6, 12 and 13. They use FP16 A/B, FP32 accumulation, 256 threads, macro tile 256×128, DepthU32, MFMA 32×32×8, wave group [2,2], wave tile [4,2], prefetch 2, GSU 1 and Stream-K 0. The four source schedule tuples differ in workgroup mapping or output vector width. All eight original linked binaries and both LLVM modes pass a four-tile, K=257 replay with the source's workgroup mapping and packed stagger, checking 131,072 outputs per replay with guard and bounds checks. This is a measured eligibility set for the explicit v3 selector. Other shapes, packet layouts and source schedules retain their existing selection rules.

[Catalog replay and source hashes](gfx90a-scratch-catalog-replay.tsv)

## Select an exact catalog row

The catalog selector also admits the eight verified 256×128 entries under the existing explicit launch ABI. The inspector reports `k0-256x128-mfma-32x32x8-scratch` for HSS and appends `-hhs` for HHS.

```bash
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$catalog"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --solution-index 5 \
  --launch-abi standalone-v3-136 --output "$out/kernel.s"
```

| Source row in each catalog | Workgroup mapping | Source swap | Stagger | Stagger stride | Global write vector width |
| ---: | ---: | --- | ---: | ---: | ---: |
| 5 | 1 | true | 0 | 0 | 4 |
| 6 | 1 | true | 0 | 0 | 2 |
| 12 | 15 | true | 0 | 0 | 2 |
| 13 | 1 | true | 0 | 0 | 1 |

The existing Equality, shape, operand-layout and launch restrictions still apply. Across both complete source catalogs, only those eight rows change status. Each emits the exact named configuration's assembly, links for gfx90a, and matches its original argument metadata in both LTO settings. All ten previously admitted rows retain their inspection results and assembly bytes. The selector refuses an omitted or 192-byte ABI and refuses mutations to schedule geometry, workgroup mapping, source swap or output width before writing any file.

[Selector checks and holdout hashes](gfx90a-scratch-yaml-selection.tsv)

Configure both device LTO builds with
`-DTL_ROCJITSU_GFX90A_RUNNER="$runner"` and
`-DTL_ROCJITSU_GFX90A_CONFIG="$profile"`. Then run the scratch witness,
two named MFMA32 families and grouped replay through CTest.

```bash
ctest --test-dir "$build" --output-on-failure \
  -R '^(llvm-k0-gfx90a-kernel|llvm-k1-gfx90a-catalog|llvm-k0-gfx90a-scratch)$'
```
