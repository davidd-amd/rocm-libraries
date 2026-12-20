# Eight MI210 source rows use four LLVM grouped requests

**Two source rows share each 128×32 request.** In the four pinned A-M/B-K HSS/HHS catalogs, rows 88 and 176 both use 128×32 MFMA 32×32×8, DepthU64 and prefetch 2. The app admits eight source selections through four typed requests. Every request produces one linked image per LTO build, for eight distinct generated images total. This raises the pinned gfx90a grouped selection from 72 to 80.

Both source rows in each catalog preserve the same problem type. A is FP16 and contiguous along M, B is FP16 and contiguous along K, and accumulation is FP32. HHS uses FP16 C/D, and HSS uses FP32 C/D. The full packet is 144 bytes with 124-byte packed records. The compact packet is 104 bytes with 88-byte packed records. External records use 196 bytes in both cases. The sources use four waves in a 4×1 wave group, workgroup `[128,2,1]`, WGM8/XCC1, one split and zero stagger. Their A/B source read widths are 8/8. [Exact source rows](gfx90a-k1-128x32-alias-scope.tsv) · [Host words](gfx90a-k1-128x32-alias-normalized-support.json)

| Source field verified in the YAML | Row 88 | Row 176 |
| --- | ---: | ---: |
| Required multiple of the matrix row count M | 1 | 8 |
| Native store width | 1 | 4 |
| SourceSwap | true | false |
| NonTemporalA and NonTemporalB | 0 / 0 | 3 / 3 |
| GlobalWriteVectorWidth | 1 | 1 |

The selector keeps each row's exact source guard, then chooses the shared request for that precision and packet. The LLVM builders use the same scalar staging and stores for both aliases. None of those changing source fields creates a new LLVM request or new assembly. [Source-to-image map](gfx90a-k1-128x32-aliases.tsv)

## How reuse was checked

The pinned 16 source files contain 2,200 grouped rows. Of the 2,128 then-uncovered rows, 432 pass the initial fragment, LDS, scalar-store and schedule screen. Each of those 432 has a distinct complete launch and geometry key. Grouping by the generated contract exposes candidate native tuning variants. For this cohort, both pinned originals per precision and packet agree with the same LLVM image and CPU reference on their source-legal inputs. The row-88 fixtures include odd M. The row-176 fixtures keep M divisible by eight. Both native rows also match the same CPU reference on those shared, legal M-aligned inputs.

All eight originals passed with ordinary buffers, both packed and external. Each LTO build verified **1,295,520 D values** and **470,688 untouched slots**. The cases test the WGM8 stripe and its remainder, a seven-workgroup prefix, K tails and batches. They also check the argument records, D guards, shifted-A and missing-bias fault controls. Inspection confirms both aliases have the same argument fields, offsets, types and wave/workgroup size as the selected image. Assembly, relocatable object and linked image repeat byte for byte per build. The original LDS footprint is 53,760 bytes, and the shared LLVM profile uses 55,296 bytes with zero scratch. Both LTO modes also rejected 15 mutations per native row, covering launch, placement and source tuning. Physical MI210 performance remains open. [Native and LLVM hashes](gfx90a-k1-128x32-alias-proof.tsv)

Both LTO builds passed 56 focused geometry and ABI fixtures. Each catalog selection matches the direct typed request and that row's alias byte for byte. All 1,000 previous catalog outputs and 36 named controls retain exact assembly. [New assembly hashes](gfx90a-k1-128x32-alias-new-assembly.tsv) · [Previous outputs](gfx90a-k1-128x32-alias-prior-assembly.tsv)

## Reproduce

The source catalog pin is `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. The writer is `72b46468583fbf282b8b207e756133547aefc3ad` with rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The AMD LLVM pin is `f58b06dce1f9c15707c5f808fd002e18c2accf7e` from ROCm 7.2.4. The same example works in both LTO builds.

```sh
catalog="$PINNED/aldebaran/110CU/GridBased/aldebaran_Cijk_Ailk_Bljk_HHS_BH_GG.yaml"
for row in 88 176; do
  "$GENERATOR" --emit-k1-yaml "$catalog" --output "row-$row.s" \
    --launch-abi standalone-v3-104 --solution-index "$row"
done
"$GENERATOR" --emit-config k1-128x32-mfma-32x32x8-a-m-b-k-hhs-compact \
  --target gfx90a --output named.s
cmp row-88.s row-176.s
cmp row-88.s named.s
```

The reusable CPU runner accepts `--gfx90a-k1-128x32 f16|f32 full|compact 88|176` to choose the source-legal fixture for either alias.
