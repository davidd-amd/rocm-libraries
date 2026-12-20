# A-only wide staging for gfx942 grouped K1

The gfx942 16×16 K1 row now has an opt-in that loads A in 128-bit groups and leaves B scalar. It supports prefetch 0, 1 and 2 through the existing LDS and MFMA builders. The default and earlier staging alternatives remain byte-identical. GPU timings are pending.

## Select A-only staging

```sh
"$GENERATOR" --emit-config k1 --target gfx942 --output k1-a-only.s \
  --prefetch 1 --lds-copy register128-a
```

The selector requires the named full HSS row with FP16 inputs, FP32 C/D, DepthU32 and A-K/B-N layout. The request uses the same A-only load and LDS publication path as the MI210 experiment. The selected gfx942 row retains its existing LDS layout and B address calculation. `register128-b` still selects B-only, `register128` still selects A+B, and omitting `--lds-copy` selects scalar.

## What passed on the CPU

The native reference is HSS row 0 in `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its HSACO SHA-256 is `df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602`.

Both LTO builds produce deterministic A-only assembly, objects and linked images at all three depths. Each image preserves the 29 native v3 fields in the 144-byte argument packet and retains 6,528 LDS bytes and zero fixed private bytes. All 18 existing gfx942 images and all 24 MI210 images reproduce their previous bytes at every artifact stage.

Each new image matches the native writer in 26 shared packed and external cases, with 660,416 D values and 161,426 untouched padding slots. The 18 directed cases verify issued operand widths, bounds and arithmetic. Each image also passes mixed epilogues and four independent launch-fault checks.

| Directed case | 128-bit A / B lane loads |
| --- | ---: |
| Aligned K32 | 64 / 0 |
| K64 with two aligned A batches | 256 / 0 |
| Odd B stride or shifted B base | 128 / 0 |
| Odd A stride, shifted A base, K tail, M edge or N edge | 0 / 0 |

Static A-only `global_load_dwordx4` sites number two at prefetch 0 or 1 and three at prefetch 2. All three schedules issue the same widths in the directed cases. [Artifact hashes and resource counts](gfx942-k1-a-only.tsv)

## What changed in the emitted code

| LTO | Prefetch | VGPRs, scalar → A-only | SGPRs, scalar → A-only | Static wait sites, scalar → A-only |
| --- | ---: | ---: | ---: | ---: |
| OFF | 0 | 88 → 92 | 76 → 82 | 18 → 29 |
| OFF | 1 | 96 → 92 | 78 → 84 | 21 → 32 |
| OFF | 2 | 112 → 108 | 76 → 82 | 21 → 32 |
| ON | 0 | 80 → 80 | 76 → 88 | 19 → 29 |
| ON | 1 | 88 → 84 | 78 → 90 | 21 → 32 |
| ON | 2 | 104 → 100 | 80 → 88 | 21 → 29 |

The guarded wide path adds static waits. VGPR and SGPR changes depend on prefetch and LTO. The dynamic load trace establishes which path runs for each input.

## Device comparison

Run the existing gfx942 device recipe with `COMPARE_A_STAGING=1` to include A-only. The optional command uses the same packed and external fixtures, native reference and both LTO modes. It checks 24 pinned artifacts for its selected prefetch depth and balances positions and predecessor pairs over a 20-round cycle. The default four-arm command and its 12-round order remain available.
