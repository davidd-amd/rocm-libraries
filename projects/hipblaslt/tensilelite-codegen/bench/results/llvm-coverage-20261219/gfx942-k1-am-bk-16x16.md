# First gfx942 grouped A-M/B-K cohort

Four pinned 16×16, DepthU32 source rows use the existing full-epilogue generator. A is contiguous along M and B along K. The typed app profile supplies the operand axes and correct C/D types through the existing K1 launch, traversal, reduction and output builders.

## Source and coverage

The references are rows 0 and 1 of `aquavanjaram_Cijk_Ailk_Bljk_{HSS,HHS}_BH_Bias_GG_HAS_SAV_UserArgs.yaml` in `aquavanjaram/gfx942/FreeSize` at `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Both precisions use FP16 A/B, FP32 accumulation, a 16×16×16 MFMA, wave64, PGR2, GlobalSplitU1, LocalSplitU1, WGM1/XCC1, SourceSwap=false and scalar output. Widths A/B are 8/4 for row 0 and 1/4 for row 1. HSS uses FP32 C/D and HHS uses FP16 C/D.

The first cohort uses the full v3 launch with 29 fields in 144 bytes, 124-byte packed records and 196-byte external records. The existing compact A-M/B-K layout helps reuse operand staging. Its 104-byte launch and 88-byte packed records are separate. The full source rows are admitted by exact index, UID, operand axes, types, read widths and schedule. The two typed requests are `k1-16x16-mfma16-a-m-b-k` and `k1-16x16-mfma16-hhs-a-m-b-k`. Each remains at DepthU32.

Among 96 rows with the existing tile, MFMA and wave layouts, 42 satisfy the source-side geometry and scheduling screen with SourceSwap=false. The first four are covered here. Another 38 require their own native captures and correctness comparisons. Fifty-one other rows use SourceSwap=true and three differ in launch geometry. [Screened rows and exact keys](gfx942-a-m-b-k-scoped.tsv)

## Verified behavior

All four original writer images come from writer commit `72b46468583fbf282b8b207e756133547aefc3ad` and rocisa `507324fffa540b53e9e2d4da45ddce57742c5417`. The prototype used the existing Clang 20.1.2 and ROCm 7.2.4 SDK `f58b06dce1f9c15707c5f808fd002e18c2accf7e` build artifacts in both LTO modes. Only the three affected program and validation translation units were rebuilt.

All eight source/LTO cases match the native launch metadata, repeat their assembly, object and linked bytes, and match both native CPU launch routes with mixed epilogues and bounds checks. Each run checks 18,374 D values and preserves 89,738 padding slots. Both original A-width-eight rows need 32 bytes of readable operand allocation slack on each side in the CPU bounds checker. The original width-one rows and all generated candidates pass ordinary bounds. The four linked files represent two configurations per LTO build. [Per-row receipts](gfx942-k1-am-bk-16x16.tsv)

The existing generic A-M/B-K request already emits the same FP32 assembly. In FP16 the previous generic output uses FP32 metadata for C and D. The typed profile supplies the existing FP16 layout and the only assembly changes to that path are the two metadata fields. Both new typed options reject DepthU64 and 128, and compact ABI requests for these full source rows produce no output. GPU correctness and timing are pending.

Both LTO builds admit exactly these four new rows across the 16,659-row corpus, raising the gfx942 grouped total from 169 to 173. All earlier accepted source records stay identical, and all 60 previously verified A-M/B-N assemblies match their saved hashes. The two focused selector and rejection test runs pass in both builds. [Prior assembly receipts](gfx942-k1-am-bk-16x16-prior-assembly.tsv)
