# MI210 grouped 16×64 with A contiguous along M

The same LLVM grouped GEMM builders now accept both A-contiguous 16×64 layouts. This adds **16 exact catalog selections**, taking the pinned gfx90a grouped set from 32 to 48. Both packed and external launches passed the CPU proof for every original and LLVM candidate. Device correctness and timing remain open.

| Source operand layout | DepthU32 row | DepthU64 row | Source rows added |
| --- | ---: | ---: | ---: |
| `Ailk_Bljk` · A contiguous along output row M, B along reduction K | 11 | 93 | 8 |
| `Ailk_Bjlk` · A contiguous along M, B along output column N | 12 | 95 | 8 |

Each pair appears in four files under `aldebaran/110CU/GridBased`, covering HHS/HSS and full/compact output options. A and B are FP16 and accumulation is FP32. HHS uses FP16 C and D, while HSS uses FP32 C and D. The full epilogue supports scale, bias and activation. The compact kernel exposes alpha and beta. [Exact catalog files and UIDs](gfx90a-k1-16x64-afree-scope.tsv)

## What changed

The application passes the selected A and B axes to the same 16×64 request factory as K/K. Sixteen rows map to IDs 84–99. The catalog checks the row identity, geometry, packet, read widths and tuning fields before choosing a request. The grouped launch, reduction, LDS and output builders use their existing operand layout fields. The same generator commands select the other operand layouts.

The source pins wave64 MFMA16, 256 threads in `[16,16,1]`, a 1×4 wave group, prefetch 2, global/local split 1, WGM8/XCC1, zero stagger and scalar stores. Source A/B read widths are 2/2 at DepthU32 and 4/4 at DepthU64. The original host words are `0x00000001` and `0x1b810008` for 110 CUs. [Normalized host fields](gfx90a-k1-16x64-afree-normalized-support.json)

| Launch form | Kernel packet | Packed record stride | External record stride |
| --- | ---: | ---: | ---: |
| Full | 144 bytes, 29 fields | 124 bytes | 196 bytes |
| Compact | 104 bytes, 22 fields | 88 bytes | 196 bytes |

## What the checks proved

For each LTO build, LLVM matched the pinned native launch metadata and CPU GEMM oracle across **981,440 output values** and **880,064 untouched slots**. The asymmetric fixtures include K tails, multiple depths, different strides, batches, mixed epilogues and a seven-workgroup prefix of a 3×10 tile grid. Every native writer used ordinary allocated buffers with bounds checks enabled. A shifted A pointer affected only the targeted second record. Removing bias from the second full record likewise affected only that record. For compact external records the extra optional slots are populated with deliberately unusable addresses, so a kernel reading them would fail the bounds check.

The 16 requests produced 32 distinct linked images across LTO off and on. Each build repeated its assembly, object and linked image byte for byte. The generated 16×64 footprint is 14,464 LDS bytes at DepthU32 and 28,800 at DepthU64, with zero scratch. Native LDS depends on the layout and depth. These resource figures describe the binaries. Physical MI210 timing and the relative performance of layouts remain unmeasured. [Native and LLVM signatures and hashes](gfx90a-k1-16x64-afree-proof.tsv)

The selected YAML path matched the named request and direct typed probe byte for byte. Both modes passed 24 focused source and request fixtures, including wrong packet, axis, geometry, read width, prefetch and tuning. The 460 previous catalog selections retained their exact assembly across both builds, and 36 additional named controls retained their hashes. [New assembly hashes](gfx90a-k1-16x64-afree-new-assembly.tsv) · [Previous assembly hashes](gfx90a-k1-16x64-afree-prior-assembly.tsv) · [Named controls](gfx90a-k1-16x64-afree-named-controls.tsv)

The rocJitsu runner uses `--gfx90a-k1-16x64 f16|f32 32|64 full|compact KK|MK|MN` after the code object and kernel symbol. The catalog CTest exercises the compiled images when a gfx90a rocJitsu runner is configured.

## Reproduce

The source catalog pin is ROCm Libraries `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The original writer pins are `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The comparison uses host Clang 20.1.2 and the ROCm 7.2.4 AMD LLVM build `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. [Source hashes](gfx90a-k1-16x64-afree-pins.tsv)


For a concrete request, set `GENERATOR` to either LTO build and `PINNED` to the extracted catalog root. The two forms below both emit HHS compact M/N at DepthU64.

```sh
"$GENERATOR" --emit-k1-yaml \
  "$PINNED/aldebaran/110CU/GridBased/aldebaran_Cijk_Ailk_Bjlk_HHS_BH_GG.yaml" \
  --output selected.s --launch-abi standalone-v3-104 --solution-index 95
"$GENERATOR" --emit-config k1-16x64-mfma16-hhs-compact-a-m-b-n-depth64 \
  --target gfx90a --output named.s
cmp selected.s named.s
```
