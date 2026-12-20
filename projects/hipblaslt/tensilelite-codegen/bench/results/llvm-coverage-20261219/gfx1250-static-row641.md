# gfx1250 Equality row 641

Row 641 is the pinned 96-CU Equality solution for M32 × N146 × K10243 and one FP16 batch. The original can take either a five-workgroup direct route or a 95-workgroup parallel route. The LLVM draft gives both routes explicit names and uses the shared StaticGrid scheduler, WMMA pipeline and FP16 output code.

| Available workspace | Native main launch | Output |
|---|---|---|
| 0 through 389,119 bytes | Grid 5, one whole output tile per workgroup | Main writes all D. No peer storage. |
| At least 389,120 bytes | Grid 95, five N tiles and 19 splits per tile | Main writes 355,072 bytes of dense FP32 workspace. PostGSU16 VW4 writes final D. |

The threshold comes from Origami's grid eligibility check, which budgets a full 32×32 FP32 tile for each of 95 workgroups. Actual parallel storage uses 19 planes of 32×146 FP32 values. The low route's six schedule words are `[161, 0xcb8727c1, 7, 161, 5, 5]`. The high route uses `[161, 0xcb8727c1, 7, 8, 95, 19]`. The first nine splits per tile consume nine blocks and the last ten consume eight. The last tile has 18 live columns, and the final K block has three live elements.

The converter has five workgroups of 256 threads. The host chooses four outputs per thread because the problem has more than 2,048 output values and M is divisible by four. The host name stays `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW4` because the compiled helper's chunk width is capped at 16. The launch passes 19 as the split count. The second chunk consumes the final three planes.

The parallel main reuses the existing tile-and-rank mapping and the K-tail mask. The converter reuses the exact-count fold from the 17-plane experiment and the VW4 addressing from the eight-plane multi-tile experiments. The direct route supplies five N columns of tiles to the existing StaticGrid scheduler and takes its workspace-free store path when ranks own complete tiles. Both named profiles accept dense or padded pitches for A and B and guard the exact shape and schedule before reading inputs. Automatic catalog admission stays closed.

## Reproduce the artifacts

From the codegen directory with the pinned ROCm 7.2.4 LLVM SDK, set `build` to the selected device LTO build and `llvm_bin` to its AMD LLVM tool directory.

```bash
gen="$build/generator-llvm-ordinary"
"$gen" --emit-config k0-32x146-wmma32-static-row641-grid5-kk --target gfx1250 --output row641-grid5.s
"$gen" --emit-config k0-32x146-wmma32-static-row641-grid95-kk --target gfx1250 --output row641-grid95.s
"$gen" --emit-converter k0-32x146-wmma32-static-row641-grid95-kk --target gfx1250 --output row641-converter.s
for stage in grid5 grid95 converter; do
  "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
    "row641-$stage.s" -o "row641-$stage.o"
  "$llvm_bin/ld.lld" -shared --no-undefined "row641-$stage.o" -o "row641-$stage.hsaco"
done
```

The scratch check assembles and links the three artifacts twice per LTO mode, compares native argument records and verifies the independent numerical oracle. The native main image has SHA-256 `b8ed35d7636c63dfd1edbf7c4ca310d42266b218d437f1c7d13e18e8f96ad5b8`. The pinned converter archive has SHA-256 `07661366263396fc9c688df4d4e9d14d447ad0098b41809eceedae9ea65e5b77`. The ordered main arguments match the 216-byte native launch packet. The native main and LLVM main encode their AMDGPU metadata notes as versions 1.1 and 1.2 respectively.

## Verification

Both LTO modes match the pinned original and the CPU oracle for all four combinations of dense 10,243 and padded 10,304 A/B pitches.

- Grid 5 matched all 4,672 FP16 results, required a nonnull marker and left the marker and guards untouched with workspace unmapped.
- Grid 95 matched 88,768 FP32 values before conversion and all 4,672 FP16 results after conversion. Prefixes 1, 19, 20, 76, 77 and 94 proved the tile-major workgroup order, the rank boundaries, and that unpublished slots stay untouched.
- The direct converter replay matched 9,344 outputs with a cancellation in plane 16 and distinct contributions from planes 17–19. It checked padded C and D and active beta and negative-zero beta with null C.
- Invalid dimensions, pitches, schedule, marker and workspace aliases returned before reading unmapped inputs. The converter rejected 18 and 20 runtime planes, an incorrect N and a wrong workspace pitch.
- The 41 main argument fields and 18 converter argument fields matched the original records. Repeating emission, assembly and linking reproduced all three outputs within each LTO mode. Twenty-eight previous named main assemblies and all 11 prior converter assemblies stayed byte-identical in both modes.

Apply the production patch on top of the row 39 compact snapshot. The CPU proof patch adds standalone replay switches to the existing rocJitsu runner and applies on top of the row 39 CTest snapshot.

[Verify and time the parallel route](gfx1250-static-row641-device.md) · [Linked image and replay receipts](gfx1250-static-row641.tsv)
