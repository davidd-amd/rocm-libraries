# Prefetch 0 and 1 for gfx942 grouped K1

The pinned gfx942 16×16 grouped kernel can use prefetch 0 or 1 with scalar, B-only or A+B staging. Both use the existing LDS reducer and B’s contiguous-N mapping. Prefetch 2 remains the default, and the comparison uses the same pinned native writer image. GPU timings are pending.

## Select a prefetch depth

```sh
"$GENERATOR" --emit-config k1 --target gfx942 --output k1-pgr1-b.s \
  --prefetch 1 --lds-copy register128-b
```

Use `--prefetch 0` for the no-prefetch loop, `--lds-copy register128` for A+B, or omit `--lds-copy` for scalar. The new option applies to the named full HSS row with FP16 A/B, FP32 C/D, DepthU32 and A-K/B-N layout. Prefetch 0 stages the next active block after releasing the current block. Prefetch 1 queues one block of global reads and publishes it into the next LDS bank. Both use the same aligned and scalar fallback paths for the selected staging widths.

## CPU evidence

The native reference is HSS row 0 in `aquavanjaram/gfx942/FreeSize/aquavanjaram_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HAS_SAV_UserArgs.yaml` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Its HSACO SHA-256 is `df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602`.

All twelve new images assemble for gfx942, reproduce their assembly, object and image bytes, and preserve the 29 native v3 fields in the 144-byte argument packet. The six prefetch-2 outputs and all 24 MI210 staging and prefetch outputs remain byte-identical through assembly, object and linked image. Explicit prefetch 2 produces the default bytes. The pinned YAML still selects the default scalar bytes.

Each new image matches the native writer on 26 shared packed and external checks, covering 660,416 D values and 161,426 unchanged padding slots. All 18 directed cases preserve the previous lane-width results, including B-only loads with A misalignment and fallback with B misalignment, K tails and tile edges. Mixed epilogues and four launch-fault checks pass for every new image. Unsupported depth, type and layout requests are rejected.

| Stage | Scalar x4 load sites | B-only x4 load sites | A+B x4 load sites |
| --- | ---: | ---: | ---: |
| Prefetch 0 or 1 | 0 | 2 | 4 |
| Prefetch 2 | 0 | 3 | 6 |

All three schedules issue the same dynamic load widths in the directed cases. All images retain 6,528 LDS bytes and zero fixed private bytes. Code-object metadata reports 80–92 VGPRs at prefetch 0, 84–96 at prefetch 1 and 100–112 at prefetch 2 across the three arms and both builds. Keep latency results grouped by prefetch depth until a matched hardware run interleaves depths using the same inputs. [Artifact hashes and static counters](gfx942-k1-prefetch.tsv)
