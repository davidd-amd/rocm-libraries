# gfx1250 Equality row 30, compact Grid256

The standalone LLVM generator now builds the pinned 128×24×128×64
FP16 GEMM with a single 256-workgroup launch. Both LTO builds matched
all 393,216 output cells in bounds-checked CPU replay. The SDK
assembled and linked each build twice with identical bytes. The result
covers correctness for this catalog shape and leaves GPU timing open.

## What changed

The typed StaticGrid extent distinguishes tiles scheduled across the
launch, strided batches, and the number of M tiles per batch. Row 30
uses 256 scheduled tiles, 128 logical batches, and two M tiles per
batch. The existing GSU1 traversal yields `tile_m = rank % 2` and
`batch = rank / 2`. The production validation allows this multi-tile
batch shape for compact, whole-tile wave32 requests with one K block
and one workgroup per tile. The app selects the exact row 30 extent
as `k0-128x24-wmma32-static-row30-grid256-compact`.
[Production patch](../../../app/k0-configuration.hpp)

The native launch uses a 216-byte code object v3 packet with 41 fields,
wave32, a 128-thread workgroup, and the following values.

| Packet region | Values |
| --- | --- |
| Universal words at 0–15 | `[1, 0, 0x401, 256]` |
| M, N, batches, K at 16–31 | `[128, 24, 128, 64]` |
| StaticGrid words at 72–95 | `[1, 0, 0x80000000, 1, 256, 256]` |
| Leading strides in elements | `A=128, B=64, C=128, D=128` |
| Batch strides in elements | `A=8192, B=1536, C=3072, D=3072` |
| Synchronizer and workspace | Nonnull synchronizer marker, null workspace |

Equality index 30, UID `0uZr0wJElzbp`, is in the pinned 96-CU HHS
catalog at commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`.
The normalized original writer image's SHA-256 is
`11e99188345565f12dffd1f85515485e9981fe8693f4fd1867da80c50889c1cc`.
The pinned Origami policy selected this tree grid at 0, 2,097,151,
2,097,152, and 33,554,432 bytes of offered workspace. The completed tiles write
directly to FP16 D. The shared Python test checks the full native
argument description and both linked code objects use the same packet.
[Catalog and host scout](/tmp/tl-gfx1250-row30-scout.p8Yyvo/gfx1250-row30-static-grid-scout.md)

## Verification

- Prefixes 1, 2, 3 and 255 prove flat workgroup order and preserve
  poison in every inactive D cell. Grid256 proves all output cells and
  sixteen D guards. Separate runs leave the synchronizer unmapped or
  map and verify all its words. Native and LLVM each match the exact
  FP16 oracle with active alpha and beta.
- Twenty-three malformed packets exercise each leading and batch
  stride, all shape and schedule words, universal header and a null
  synchronizer. A, B, C, workspace and synchronizer are unmapped. D
  starts poisoned and stays unchanged. The generator also rejects the
  wrong target, input/output formats, operand layout, prefetch and
  conversion request.
- Both LTO modes preserve all 30 earlier StaticGrid assemblies and
  12 converters byte for byte, including row 39, row 246 and row 641.
  [Exact holdout SHA-256s](gfx1250-static-row30-holdouts.tsv)
- The LLVM image uses WMMA and declares zero private memory. Static
  resources differ from the native writer. Native declares 29,952 LDS
  bytes, 90 SGPRs and 137 VGPRs. LLVM declares zero LDS bytes and
  87/174 SGPRs/VGPRs without LTO or 88/210 with LTO. These are compiler
  outputs and establish neither runtime cost nor speed.

| Device LTO | Linked code object SHA-256 |
| --- | --- |
| Off | `3e2e0e4d4902f189b854f42446f58da224ebbe7aad2074575dae0941f4d771a6` |
| On | `e6c61e214874ad0741b8e59cb96283ea939eb9217c3b614e27d6d5aa2eefad8b` |

Apply the production patch after the row 641 production patch. Apply
the [focused replay patch](../../../test_llvm_gfx1250_row30.py) after
the row 641 CPU and CTest patches. Configure with the existing LLVM
SDK and LDS pilot options. For native rocJitsu comparison, also set
`TL_ROCJITSU_GFX1250_RUNNER`, `TL_ROCJITSU_GFX1250_CONFIG`, and
`TL_ROCJITSU_GFX1250_ROW30_MAIN`. Ensure the runner contains the row 30
fixture. Run the following for each device LTO build.

```sh
ctest --test-dir "$BUILD" -R '^llvm-k0-gfx1250-static-row30(-rocjitsu)?$' --no-tests=error --output-on-failure
```

After composing the row 641 tests and the row 30 tests, both LTO
builds passed all five selected CTests. The selection covers rows
30 and 641 assembly and native replays, plus row 39 grid128 compact replay.
[Composed tests without LTO](/tmp/tl-gfx1250-row30-compose.DMsBjq/ctest-OFF-native.log) ·

[Select the pinned Equality source](gfx1250-static-row30-yaml.md) · [Verify and time Grid256](gfx1250-static-row30-device.md)
