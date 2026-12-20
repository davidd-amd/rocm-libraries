# gfx1250 grouped GridBased rows 0 and 1

Eight pinned GridBased catalogs share one four-wave WMMA launch. Their variants cover FP16 inputs and either FP32 or FP16 C/D, across A contiguous along M or K and B contiguous along K or N. All eight LLVM variants call the existing grouped argument router, tile mapping, WMMA reduction and output epilogue. The generator uses a typed configuration and a launch guard that accepts packed or external grouped records with GSU1. A packet with GSU2 previously wrote outside the direct-output allocation in HSS and now returns before loading records.

## Source and launch

- Catalog and host writer pin `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. See [gfx1250-gridbased-grouped-proof.tsv](gfx1250-gridbased-grouped-proof.tsv) for all catalog paths, source hashes and row UIDs.
- ExactLogic `[32,32,1,256]` selects solution index 1 in each catalog. The other two source solutions are 256×128 and 256×256.
- The wave32 WMMA is `16×16×32`. The `32×32` output tile uses one fragment per wave with a physical `2×2` wave group. The writer's `[32,4,1]` becomes a flat 128-thread workgroup in the host. DepthU256 and prefetch 2 are fixed in the named profile.
- The native v3 kernel argument segment is 144 bytes with 29 fields and 8-byte alignment. Packed arguments use an initial 4-byte starting workgroup per record followed by each record payload. External arguments use the same 196-byte user-record stride as the grouped helper already implements. A null optional vector scale leaves scalar host alpha active. The K/K HSS source additionally supports device scalar alpha on bit 11, which is a separate proof.
- On a 96-CU setup the first internal word is `0x00200001` (GSU1, StaggerU32, shift 0, mapping 0) and the second is `0x18080008` (WGM8, XCC8, XCC group 96). See the pinned `ContractionSolution.cpp` functions `calculateInternalArgs` lines 1943–1965 and 1998–2017 and `generateSingleCallGroupedGemm` lines 3707 and 3768–3798. The test changes only split count for the malformed case.

## Proof

Both device LTO modes passed `llvm-k1-gfx1250-gridbased` and `llvm-k1-gfx1250-gridbased-rocjitsu`. Repeated assembly, ELF objects and linked images match byte for byte within a build mode. All 29 ordered metadata fields, segment size, alignment, workgroup size and wave size match the pinned originals for each variant. Each positive raw replay compares 3,846 D cells and 950 padding slots for two exact-size GEMMs and one batched, strided, two-edge K-tail case. Both packed and external routes preserve the argument buffer, leading/trailing D guards and every output padding value. Each malformed split launch leaves all 2,544 output slots unchanged. Fifty existing assemblies per build mode stayed byte-identical, including all measured gfx1250 StaticGrid configurations and prior grouped WMMA variants.

The current scalar LLVM lowering uses no LDS in these profiles. The original uses 65,536 bytes. The linked metadata records different register counts. These facts are assembly properties. The profile has not been timed on hardware.

## Reproduction

Build the component with the pinned ROCm LLVM 22 SDK, device LTO ON and OFF, and configure the gfx1250 rocJitsu runner/profile. Run this selection in each build.

```sh
ctest --test-dir "$build" -R '^llvm-k1-gfx1250-gridbased(-rocjitsu)?$' --output-on-failure
```

## Neighbors

The 256×128 K/N HSS source row reserves 229,376 LDS bytes and 894 VGPRs with 8×4 fragments per wave. Its 256×256 counterpart reserves 65,536 LDS bytes and 1,020 VGPRs with 8×8 fragments per wave. The 256×128 LLVM profile extends the typed WMMA bounds to 8×4 only for this launch shape and reuses the 144-byte packet, routing, tile traversal and output epilogue. Packed and external replay match the normalized original and both LTO builds for aligned, edge/K-tail and mixed epilogue fixtures. The 256×256 profile remains outside the verified set. The original 256×128 source required removing four redundant low-half source modifiers from register-window operands for the pinned assembler. The linked input and the exact normalization are recorded in the [device comparison](gfx1250-gridbased-grouped-device.md). The separate 16 gradient rows need bias reduction or an auxiliary-output activation path.

## Device alpha and catalog ingestion

The K/K HSS configuration enables the K/K HSS writer's per-record device scalar. The native and generated kernels read three different device scalars from their packed or external records with internalArg0 `0x00200801`. The fixture supplies a deliberately incorrect host alpha to detect a mistaken fallback. Both LTO builds match the native results. The same checks cover host alpha, active scale vectors, bias and activation, and the seven remaining grouped outputs stay byte-identical from the first patch.

The catalog reader uses the already-verified named request for each of the eight pinned positional GridBased files. It binds each exact source fingerprint and solution index 1 to a 144-byte standalone-v3 request. The pinned K/N HSS catalog also accepts explicit solution index 0 with the same launch ABI. Its acceptance scope is the recorded files and fixed single-split route. Run the existing CLI with the inspected source path.

```sh
"$build/generator-llvm-ordinary" --inspect-k1-yaml "$catalog"
"$build/generator-llvm-ordinary" --emit-k1-yaml "$catalog" --target gfx1250 \
  --output "$new_assembly" --solution-index 1 --launch-abi standalone-v3
```

Each accepted YAML case exactly matches its named assembly in both LTO modes. A row-0 request without an explicit index, row 0 in the other seven catalogs, row 2, changed source bytes, and standalone-v3-104 fail before an output file appears.
