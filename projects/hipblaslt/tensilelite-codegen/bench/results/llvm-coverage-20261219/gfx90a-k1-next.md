# MI210 grouped 64×64 and 16×16 DepthU128

**Eight more exact source selections bring the pinned MI210 grouped catalog from 48 to 56.** They use the existing LLVM grouped launch, LDS staging, reduction and output builders. Each original matches the generated launch interface and CPU GEMM results through packed and external launch records, with device LTO off and on.

| Native source families under `aldebaran/110CU/GridBased` | Row | Tile and MFMA | Source launch requirements | Added |
| --- | ---: | --- | --- | ---: |
| `aldebaran_Cijk_Alik_Bjlk_{HSS,HHS}_BH_{Bias_GG_HAH_SAV,GG}.yaml` | 0 | 64×64, 32×32×8, DepthU32 | A contiguous along K, B along N, 256 threads, M multiple 1, A/B read widths 1/1 | 4 |
| `aldebaran_Cijk_Alik_Bljk_{HSS,HHS}_BH_{Bias_GG_HAH_SAV,GG}.yaml` | 236 | 16×16, 16×16×16, DepthU128 | A and B contiguous along K, 64 threads, M multiple 8, A/B read widths 8/8 | 4 |

Both use FP16 inputs, FP32 accumulation, prefetch 2 and single global and local splits. HHS uses FP16 C/D. HSS uses FP32 C/D. Each family includes a 144-byte, 29-field full packet with a 124-byte packed record and a 104-byte, 22-field compact packet with an 88-byte packed record. Both use 196-byte external records. The native host words at kernel argument bytes 4 and 8 are `0x00000001` and `0x1b810008` for 110 CUs, WGM8, XCC1 and zero stagger. [Exact source rows](gfx90a-k1-next-scope.tsv) · [Normalized host fields](gfx90a-k1-next-normalized-support.json)

## Source rules the selector checks

The 64×64 row uses four waves in a 2×2 wave group. The two compact YAML files retain a bias-type list of `[0,4]` with `UseBias: 0`. The selected kernel’s 104-byte metadata and CPU test with deliberately unusable external optional pointers confirm the compact launch contract. The reader accepts that exact inert list for the proven K/N rows. The ABI check distinguishes that 104-byte grouped packet from the existing 136-byte ordinary K0 packet.

The 16×16 row uses a single wave. Both packet types require M divisible by 8 and source non-temporal values A/B=3/3. The full row uses source swap and store width 1. The compact row disables source swap and uses store width 4. The initial compact test used M=19, where the original wrote a D padding cell. The legal M=8 and M=24 fixtures keep the padding unchanged, including the half-width M edge. The selector checks the source’s declared multiple, store width and source-swap setting.

## CPU verification

All eight originals used ordinary buffers. The independent CPU GEMM oracle checked **692,464 D values** and **319,216 untouched slots** for each LLVM build across both routes. Fixtures cover a full WGM8 stripe, its remainder, a seven-workgroup prefix, asymmetric strides and tiles, K tails, batches, and full epilogue scale, bias and activation. A shifted A pointer and a missing full-packet bias each affect only the targeted second record. Both LTO modes reproduce assembly, object and linked code bytes. The generated profiles each use 25,856 LDS bytes and zero scratch. The corresponding originals use 25,088 and 25,600 LDS bytes. [Per-row checks and hashes](gfx90a-k1-next-proof.tsv)

Every actual source selection produces the same assembly as the named request and direct typed probe. The 476 previous catalog rows preserve assembly across both builds, and 36 named controls preserve their hashes. The focused checks verify the source and request guards, kernel metadata and MFMA instruction form. Six existing K0 MFMA32 configurations also retained their 136-byte packet and assembly in each mode. Device correctness and timing remain open. [New assembly](gfx90a-k1-next-new-assembly.tsv) · [Previous assembly](gfx90a-k1-next-prior-assembly.tsv) · [Named controls](gfx90a-k1-next-named-controls.tsv)

## Reproduce

The original catalog pin is ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The writer uses `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. Both incremental builds use host Clang 20.1.2 and ROCm 7.2.4 AMD LLVM `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. [Source hashes](gfx90a-k1-next-pins.tsv)

Set `GENERATOR` to either LTO build and `PINNED` to the extracted catalog directory. For the compact FP16-output 64×64 kernel run

```sh
"$GENERATOR" --emit-k1-yaml \
  "$PINNED/aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bjlk_HHS_BH_GG.yaml" \
  --output selected.s --launch-abi standalone-v3-104 --solution-index 0
"$GENERATOR" --emit-config k1-64x64-mfma-32x32x8-hhs-compact \
  --target gfx90a --output named.s
cmp selected.s named.s
```
