# LLVM GEMM coverage expansion

The standalone generator builds ordinary K0 and grouped K1 on seven
targets. The results measure functional correctness in CPU replay.

| Coverage | Current |
| --- | ---: |
| Distinct linked binaries passing replay in the baseline sweep | 1,498 |
| Ordinary source rows accepted in the pinned sample | 192 of 5,749 |
| gfx90a grouped source rows accepted in the pinned sample | 24 of 2,200 |
| gfx942 compact grouped rows accepted in the pinned sample | 30 of 920 |
| gfx942 full grouped v3 rows accepted in the pinned FreeSize sample | 30 |
| Explicit gfx950 Stream-K launch profiles | 26 |

Binary counts deduplicate by linked HSACO hash. Distinct build modes,
storage layouts and schedules can generate separate binaries for one
catalog solution.

The previous full campaign passed 181 CTests with device LTO off
and 179 with it on, plus all 16 benchmark Python unit tests. The two
gfx1100 runtime-generation tests require device LTO off. A separate
legacy build with LLVM code generation disabled passed all 82 CTests. The
gfx1250 StaticGrid, gfx950 Stream-K and gfx90a/gfx942 grouped additions
passed 38 focused CTests in each LTO build.

## Shared builders

| Capability | Reuse and scope | Correctness proof |
| --- | --- | --- |
| Grouped K1 on gfx942 | The existing wave64 launch, routing, MFMA and output builders target gfx942. | The 144-byte ABI, both grouped routes, sparse records, mapped partial grids and injected pointer and bias faults passed in rocJitsu with device LTO on and off. |
| Compact grouped K1 on gfx90a and gfx942 | Both targets share a 104-byte launch packet and alpha/beta-only output. Packed records use 88 bytes. External records use 196 bytes. | Both LTO modes match the original writer on packed and external routes. [gfx90a DepthU32 K/K](gfx90a-k1-compact.md) · [gfx90a DepthU32 A-free](gfx90a-k1-compact-a-free.md) · [gfx90a DepthU64](gfx90a-k1-compact-depth64.md) · [gfx942 32×32](gfx942-k1-compact.md) · [gfx942 smaller tiles](gfx942-k1-compact-small.md) · [gfx942 DepthU64](gfx942-k1-compact-depth64.md) |
| Grouped K1 on gfx1100 | The same grouped routing feeds the scalar wave32 WMMA16 path. The target uses prefetch 0 and device LTO off. | Both backend optimization levels passed grouped replay and the injected faults. The ABI uses 32 threads, a 144-byte launch packet and zero LDS. |
| Alternate A/B layouts | The configuration states which axis is contiguous for each operand. The scalar loaders use those axes while matrix multiplication and output stay shared. | Repeat builds match assembly, object and linked bytes. CPU replay checks non-square shapes, padding, odd strides, shifted addresses and pointer-array or grouped launches. |
| BF16 bias | Bias selector 7 converts BF16 to FP32 before the existing epilogue. | ABI, repeatability and linked CPU execution tested for K0 and K1 on gfx90a and gfx950 with LTO on and off. |
| FP16 C/D with FP32 accumulation | C loads widen to FP32 and the epilogue rounds D once for storage. The option supports direct output with one split. | Linked CPU tests cover exact FP16 stores, rounding ties, odd strides, padding and untouched output on unsupported split counts. They also exercise BF16 bias and FP16 C/D together. |
| gfx942 four-plane split-K | HHS rows 303 and 95 and BBS row 32 share the reduction, FP32 workspace and conversion grid. Their launch configurations select round-robin or interleaved workgroups. | Both LTO settings passed native workspace and final D comparison, converter width checks and partial-grid mapping. [HHS results](gfx942-hhs-rows303-95.md) · [BBS results](gfx942-bbs-row32.md) |
| Select ordinary CDNA catalog solutions | The YAML reader resolves a solution index, validates its source ISA and maps supported geometry into existing builders. | The frozen K0 input reproduces its prior bytes. Native gfx90a and gfx942 selections match named configurations. Stream-K selection requires the explicit part count and a verified source row. |

K0 is ordinary GEMM and K1 is grouped GEMM. The default A layout has
K contiguous. The default B layout has its free matrix axis contiguous.
This request keeps K contiguous for both operands. The supplied strides
are measured in elements of each operand.

```bash
"$build/generator-llvm-ordinary" --emit-config k1 --target gfx942 \
  --output "$out/k1-b-k.s" --operand-layout b-k
```

The choices are `a-free`, `b-k` and `a-free-b-k`. They select scalar
operand loads. The new output options are `--bias-format bf16` and
`--cd-format f16`. Physical device comparisons for these variants remain
open.

The operand-layout sweep produced **60 distinct linked binaries** from
60 configurations. All 447 correctness launches passed, and all 84
grouped pointer and bias perturbations were detected. Each result is
tied to the assembly, object and code-object hashes.
[Results by configuration](operand-layouts.tsv)

## gfx1250 layouts and mixed precision

The gfx1250 wave32 path now reuses the scalar operand loaders for
alternate layouts even in builds that enable wide staging. Across both
device LTO modes, the sweep covered 108 configurations and produced
108 distinct binaries. All 918 rocJitsu launches and 216 negative
controls passed. The larger tiles use prefetch 1 or 2. The base tiles
also cover prefetch 0.
[gfx1250 results](gfx1250-operand-layouts.tsv)

One 16×16 one-wave request uses three pinned GridBased operand layouts.
The 64×32 StaticGrid request reuses the WMMA staging and the same
publish and fold as gfx950 Stream-K, with a wave32 workspace layout.
Two- and three-workgroup launches match the pinned native writer's D
and FP32 workspace. The two-tile case also verifies a workgroup that
publishes a partial for its first tile and owns its next tile.
[One-wave layouts](gfx1250-one-wave.md) · [Two workgroups](gfx1250-static-row26.md) · [Three workgroups](gfx1250-static-row26-three.md) · [Two output tiles](gfx1250-static-row26-cross-tile.md) · [K and N tails](gfx1250-static-row26-tails.md) · [Whole and split tiles](gfx1250-static-row26-mixed-whole.md)

The exact gfx1250 Equality row 39 uses M64 N24, 128 batches
and K192. The named compact profiles reuse the same mapper for
both the grid85 peer-workspace route and the grid128 whole-tile
route. Native and LLVM match all 196,608 FP16 outputs on each
route. [Compact row 39 and launch packets](gfx1250-static-row39-compact.md) · [Pinned YAML selection](gfx1250-static-row39-yaml.md) · [GPU correctness and timing](gfx1250-static-row39-device.md)

The same StaticGrid traversal maps row 30's two M tiles per
batch at Grid256 and row 641's five N tiles. Row 30 has no peer
workspace. Row 641 either writes D directly at Grid5 or folds
nineteen partials at Grid95 and uses the existing paired converter
benchmark.
[Row 30 CPU proof](gfx1250-static-row30.md) · [Row 641 CPU proof](gfx1250-static-row641.md)

The 32×32 K/K row 246 reuses the same StaticGrid scheduler, WMMA
reduction and peer fold. Its native workspace is stored by component
across all 128 threads. The same table defines CLI help, dispatch and
validation for the named requests. [Component-major workspace proof](gfx1250-static-row246.md)
The same map works for two output tiles, including a partial second tile
and separate and combined K/N tails.
[Two output tiles](gfx1250-static-row246-cross.md) · [K/N masks and workspace zeros](gfx1250-static-row246-tails.md) · [Whole and split tiles](gfx1250-static-row246-mixed-whole.md)

The shared traversal also covers row 246 at its exact Equality shape.
With 4,096 strided batches, it visits 4,092 whole batches and then
performs the four Stream-K batches. Each LTO build matches 4,194,304
native FP16 outputs and both peer workspace planes.
[Exact Equality launch](gfx1250-static-row246-equality.md)

The same typed scheduler generates the pinned host's workspace-dependent
grids. Grid 96 uses 393,216 bytes of workspace and writes 64 peer planes.
The grid-4,096 fallback writes each batch directly to D and leaves the
peer addresses untouched. Both grids match all native output values.
[Grid 96](gfx1250-static-row246-grid96.md) · [Grid 4,096](gfx1250-static-row246-grid4096.md)

The same WMMA and StaticGrid builders also generate an explicit long-K
row 246 launch with eight independent FP32 planes. The host-selected
native converter produces the final FP16 values in CPU replay.
[Eight-plane launch and checks](gfx1250-static-row246-parallel.md) · [Generated LLVM converter](gfx1250-static-row246-llvm-converter.md) · [Longer reductions and multiple tiles](gfx1250-static-row246-more-splits.md) · [Odd-N edge tile](gfx1250-static-row246-odd-n.md) · [Partial K block](gfx1250-static-row246-k-tail.md) · [K6145 and twelve split planes](gfx1250-static-row246-k6145.md) · [K8193 and sixteen split planes](gfx1250-static-row246-k8193.md) · [Seventeen-plane converter](gfx1250-static-row246-k8641.md)

BF16 A/B uses the CDNA MFMA16 instruction and the same 16-bit staging
as FP16. FP16 and BF16 C/D widen C for the FP32 epilogue and round once
when storing D. That direct-output path requires a split count of one.
The raw replay encoded the expected storage bits separately, then
dispatched the actual linked binaries. Across gfx90a, gfx942, gfx950,
gfx1100 and gfx1250, 264 distinct layout and precision combinations
passed 2,244 buffer-checked launches and detected 528 injected faults.
BF16 A/B was exercised on the three CDNA targets. The wave32 tests
used FP16 A/B with either narrow C/D format.
[Mixed-precision results](mixed-precision-layouts.tsv)

## Additional target, tile and split coverage

| Capability | What changed in the generator | Functional verification |
| --- | --- | --- |
| K0 and K1 on gfx1200 and gfx1201 | The same wave32 WMMA16 implementation handles both targets, four operand layouts and three C/D formats. This path uses prefetch 0 with device LTO off. | 96 binaries at backend O1 and O2, 816 successful launches and 192 detected faults. gfx1201 uses the R9700 functional profile. gfx1200 uses a retargeted synthetic profile. |
| Larger grouped K1 tiles on gfx90a, gfx942 and gfx950 | The K1 routing and launch packet are reused for 16×32, 32×16 and 32×32 tiles with prefetch 0, 1 or 2. | 54 binaries with LTO on and off, 648 successful launches and 216 detected faults. Six more gfx942 FP16 C/D binaries passed 72 launches and detected 24 faults. |
| K0 DepthU64 and BF16 MFMA32 on gfx950 | The same reduction builder stages 64 K elements per block for the 32×32 MFMA16 and 32×64 MFMA32 tiles. BF16 A/B also uses the MFMA32 tile at DepthU32 or 64. | Focused checks cover partial and full blocks, the launch ABI, repeatability and the existing DepthU32 assembly. |
| Split-K output | The replay reads each output plane back and compares it with a reference that accounts for the requested operand layout, precision and reduction depth. gfx950 also runs the original conversion kernel. | 51 binaries passed 204 split launches and caught all 51 deliberately shifted workspace arguments. Twelve binaries were new to the other sweeps. |

[RDNA4 results](rdna4-coverage-results.tsv) · [Grouped CDNA results](cdna-k1-geometry-results.tsv) · [gfx942 FP16 C/D results](gfx942-hhs-k1.tsv) · [Split-K results](split-layouts.tsv)

Two gfx90a K0 kernels with FP16 or BF16 output write FP32 split-K
workspace. The original writer's converter reads the planes and writes
the final narrow output. rocJitsu compared all plane and output values
and detected a deliberately shifted workspace argument with each LTO
setting. [Narrow split-K report](gfx90a-k0-narrow-split.md)

The gfx942 K0 preshuffled-A configuration reuses the scalar MFMA staging
path with an address calculation for hipBLASLt's COL16_4R8 storage.
It matches all 33 launch argument records and the original writer's
4,147 GEMM values and 799 padding checks in each LTO mode. Supplying
ordinary A storage where the kernel expects COL16_4R8 fails the numerical
comparison. [Preshuffled-A report](gfx942-k0-preshuffled-a.md)

## Mixed FP16 and FP8 on gfx942

A or B can use one-byte FP8 FNUZ storage. The scalar staging code asks
LLVM to widen those values and feeds the existing FP16 matrix
instruction. The output builder applies scalar input scales to alpha in
the original multiplication order when the selected packet contains
scale fields.

| Launch contract | Evidence across both operand positions and LTO settings |
| --- | --- |
| Unscaled, 26 arguments in 136 bytes | Exact original v3 metadata, deterministic binaries, 2,032 checked outputs and 512 guards per binary. Wrong element width and wrong FP8 encoding both fail the numerical check. |
| Scalar-scaled, 35 arguments in 192 bytes | Exact original v3 metadata, deterministic binaries, 8,640 checked outputs and 2,208 guards per binary. A rounding fixture detects reassociation of the two scales. |

[Unscaled FP8 report](gfx942-unscaled-fp8-shared.md) · [Scalar-scaled FP8 report](gfx942-scaled-fp8-shared.md)

The same FP8 path also builds 64×16 B-FNUZ tiles with DepthU128. Two
typed requests cover 12 catalog rows and pass the original packet and
CPU replay comparisons with device LTO on and off.
[Wider FP8 report](gfx942-fp8-64x16.md) · [YAML proof](gfx942-fp8-64x16-yaml-proof.tsv)

## Grouped catalog coverage on gfx942

Two groups of source rows differ from accepted neighbors in the
native writer's operand read width. Twelve compact rows change A
width and fourteen full-epilogue rows change B width. Each row keeps
the accepted LLVM implementation and matches its own native ABI and
both CPU launch routes. The pinned 16,659-row census increases from
76 eligible rows to 102.
[Compact cases](gfx942-k1-compact-read-widths.md) · [Full cases](gfx942-k1-full-read-widths.md) · [Census](gfx942-grouped-coverage.md) · [First BBS row](gfx942-k1-bbs-row1958.md) · [Full A-M/B-N rows](gfx942-k1-am-bn-depth32.md) · [A-M/B-N DepthU64 and DepthU128](gfx942-k1-am-bn-depth64-128.md) · [A-M/B-N 32×16 rows](gfx942-k1-am-bn-32x16.md) · [A-M/B-N 64×16 rows](gfx942-k1-am-bn-64x16.md) · [Remaining A-M/B-N 16×64 and 32×32 rows](gfx942-k1-am-bn-final.md)

All 66 screened full-epilogue A-M/B-N rows now map to 30 LLVM
configurations per LTO build. The pinned census then reaches 169 rows. The
CPU comparisons cover both grouped launch routes and pinned native ABI.
Timing for these rows remains open.

Four full-epilogue A-M/B-K rows use the same grouped launch and
reduction, with B contiguous in K and an explicit C/D type.
They increase the pinned census to 173. Both native CPU routes
and the launch metadata match in each LTO build. The next 38 use
the same builders at five tile geometries and three depths. The
census reaches 211 rows at that stage. Fifty-four more native
rows differ in SourceSwap or workgroup scheduling and emit
existing LLVM programs byte for byte. They raise the census
to 265, covering 96 A-M/B-K rows with 30 configurations per
LTO build.
[First SourceSwap aliases](gfx942-k1-source-swap.md) · [WGM8 aliases](gfx942-k1-source-swap-wgm8.md) · [Remaining WGM1 aliases](gfx942-k1-source-swap-rest.md)

The full-epilogue K/K path uses both operands contiguous in K
and the existing group launcher. Thirty typed configurations
cover five tile shapes and three depths per LTO build. Forty-seven
source aliases and three WGM8 choices reuse those programs. The
pinned grouped census reaches 345 rows at that stage. The next
19 native BF16 rows use the same MFMA16 generator through seven
new typed configurations or an existing program. Thirty-eight
K/N SourceSwap aliases reuse 24 existing programs. The pinned
catalog reaches 402 rows at that stage. Thirteen more FP16 K/N
MultipleBuffer rows reuse four existing kernels. Thirteen BF16 K/N
rows use four new typed configurations of the same grouped builder.
Those additions bring the pinned gfx942 census to 428 rows. Both
preserve the full grouped ABI and match the original in both launch routes
with LTO on and off. Two further HSS and HHS GridBased rows reuse the
existing 16×16 K/K programs with XCC8 workgroup mapping. Both pass full-grid
and prefix replay, taking the sampled census to 430. Two 16×32 FreeSize
rows at DepthU128 reuse the K/K path for HHS and BBS. Both preserve
the 144-byte launch contract and match the writer in packed and external
replay. Four K/N 64×32 and eight K/N 16×128 rows reuse the shared
fragment builder, including both FP16 and BF16. They bring the
sampled census to 444 rows. Ten more K/N DepthU128 rows reuse
the same fragment builder in 64×32 and 32×64 orientations. The
sampled census reaches 454 verified rows there. Ten further HHS,
HSS and BBS rows use the same fragment geometry with source-specific
accumulation and bank fields, taking the verified census to 464. Twelve 16×256 K/N rows
then use four column fragments per wave through three generated
configurations. Eight K/K and K/N rows at 16×256 and 48×256
close the four-fragment screen with 484 verified rows. Four 16×192
HHS and BBS rows use three column fragments and take the verified
catalog to 488. Two HSS configurations are named and require
a packed or external launch with GSU1. They match the original
for that contract and reject ordinary and multi-split packets. The mirrored 192×16 geometry adds three HHS rows for a verified
catalog of 491. Two more named HSS requests use the same
grouped single-split contract. Six 48×128 rows with three row
and two column fragments pass the full v3 packet and take
the catalog to 497 without spill or private memory. Two 96×96 HHS rows use three
fragments along both axes, taking the catalog to 499. The two HSS
variants are named with an explicit grouped single-split contract.
Four 96×32 DepthU64 rows fit paired LDS banks and pass both launch
routes without spills, taking the verified catalog to 503. Two HSS
profiles use explicit grouped single-split requests. The 96×32 and 32×96
DepthU32 variants add eight spill-free HHS and HSS rows, taking the
verified catalog to 511. The rotated geometry reuses the same fragment
allocator and both launch routes. Twelve 48×64 and 64×48 rows use
a single row or column of waves and take the catalog to 523. Their
K/N and K/K variants keep the same MFMA16 builders.
The DepthU128 layouts fit within
64 KiB of LDS, and both LTO modes match the original packet and
exact CPU results on both launch routes. Four 16×192 DepthU32 HHS rows with A contiguous in M and B
contiguous in K reuse one typed request. All four match their native outputs under both launch routes,
taking the inspected catalog to 527 admitted rows. The next sixteen HHS/HSS M/N rows share four existing
16×16 requests at DepthU32/64. Sixteen more M/N rows reuse the 32×16 and 64×16 programs,
bringing the same sample to 559. Eight more 16×64 M/N rows reuse four already verified LLVM programs and increase the sample to 567. Six 32×32 M/N rows at DepthU32, 64 and 128 reuse six programs and bring the total to 573. [Four M/K aliases](gfx942-k1-16x192-am-bk.md) · [16×16 M/N aliases](gfx942-k1-am-bn-source-swap.md) · [Rectangular M/N aliases](gfx942-k1-am-bn-rectangular.md) · [16×64 M/N aliases](gfx942-k1-am-bn-n64-source-swap.md) · [32×32 M/N aliases](gfx942-k1-am-bn-32x32-source-swap.md)

The next 42 exact M/K rows use the compact 104-byte v3 ABI and share 30 existing LLVM programs. They run with the same packed and external input records as the prior compact selection. The larger catalog now admits 615 rows. [Compact M/K aliases](gfx942-k1-compact-source-swap.md)

Sixteen additional full-packet K/K and K/N rows reuse existing LLVM programs and bring the checked sample to 631. The table records each pinned solution, required packet and linked image hash. [Full-packet K/K and K/N aliases](gfx942-k1-full-unswapped-source.md)

The named 64×64 gfx942 MFMA32 configurations use the same reduction builder as gfx90a. DepthU32 and DepthU64 share the same configuration names. [Native source comparisons and CPU evidence](gfx942-k1-mfma32-64x64.md) The explicit 64×128 BBS profile checks the same FP32 accumulation with BF16 operands and output. [BF16 row 919 comparison](gfx942-k1-row919-bf16-mfma32.md)

[GridBased K/K aliases](gfx942-k1-kk-gridbased.md) · [16×32 K/K](gfx942-k1-kk-16x32.md) · [64×32 K/N](gfx942-k1-kn-64x32.md) · [16×128 K/N](gfx942-k1-kn-16x128.md) · [DepthU128 64×32 and 32×64](gfx942-k1-kn-depth128-fragments.md) · [Bounded fragment cohort](gfx942-k1-bounded-fragments.md) · [Four column fragments](gfx942-k1-four-column-fragments.md) · [Remaining four-fragment rows](gfx942-k1-residual-four-fragments.md) · [Three column fragments](gfx942-k1-three-column-fragments.md) · [Named HSS single-split](gfx942-k1-hss-single-split.md) · [Three row fragments](gfx942-k1-three-row-fragments.md) · [Three by two fragments](gfx942-k1-three-by-two-fragments.md) · [Three by three fragments](gfx942-k1-three-by-three-fragments.md) · [96×32 DepthU64](gfx942-k1-96x32-depth64-fragments.md) · [96×32 and 32×96 DepthU32](gfx942-k1-rotated-three-fragments.md) · [48×64 and 64×48 linear waves](gfx942-k1-linear-three-fragments.md) · [Row 281 paired LDS](gfx942-k1-row281-paired-lds.md) · [Row 281 bounded addressing and output](gfx942-k1-row281-output-unroll.md) · [Row 245 paired LDS](gfx942-k1-row245-paired-lds.md) · [Row 399 DepthU128 paired LDS](gfx942-k1-row399-paired-lds.md) · [Row 399 FP32-output single-split comparison](gfx942-k1-row399-hss-paired-lds.md) · [BF16 row 93 paired LDS](gfx942-k1-row93-bbs-paired-lds.md)
[FP16 MultipleBuffer aliases](gfx942-k1-kn-hhs-mb.md) · [BF16 K/N](gfx942-k1-kn-bbs.md)
[BF16 K/K WGM1](gfx942-k1-kk-bbs.md) · [BF16 K/K WGM8](gfx942-k1-bbs-wgm8.md) · [K/N aliases](gfx942-k1-kn-source-swap.md)
[Typed K/K configurations](gfx942-k1-kk-cohort.md) · [K/K aliases](gfx942-k1-kk-aliases.md) · [K/K WGM8 host words](gfx942-k1-kk-wgm8.md)
[First A-M/B-K cohort](gfx942-k1-am-bk-16x16.md) · [Remaining screened A-M/B-K rows](gfx942-k1-am-bk-deep.md)

## gfx1250 one-wave device alpha and full-block addressing

The one-wave GridBased K/K row reuses the WMMA builder. Its named device-alpha
request reads scalar alpha from the existing argument field when the host sets
bit 11. Both alpha sources match the original's CPU results and launch ABI.
The aligned wave32 K0 option supplies a full-block address in the portion of
the loop that consumes only full K blocks. CPU replay issued 2.10% and 1.86%
fewer instructions with LTO off and on, respectively. Device timing is pending.
[Device-scalar correctness](gfx1250-gridbased-kk.md) · [Addressing proof](gfx1250-k0-full-block-address.md) · [Paired GPU commands](gfx1250-k0-full-block-address-device.md)

## gfx90a grouped 16×64

The pinned MI210 grouped catalog now admits 80 rows. Twenty-four 16×64
rows reuse the MFMA16, staging and grouped output builders for K/K,
M/K and M/N layouts, two reduction depths and both launch packets.
CPU replay matches the native launch metadata and outputs on packed
and external routes for both LTO settings. One-bank LDS is also available
as a named option for the two DepthU64 128×16 and 16×128 orientations.
It removes 32 KiB of fixed LDS per workgroup and retains prefetch 2.
[K/K proof](gfx90a-k1-16x64.md) · [M/K and M/N proof](gfx90a-k1-16x64-afree.md) · [64×64 and DepthU128](gfx90a-k1-next.md) · [128×16 and 16×128](gfx90a-k1-128x16-and-16x128.md) · [Eight 128×32 aliases using four requests](gfx90a-k1-128x32-aliases.md) · [MI210 row 138 device check](gfx90a-k1-16x64-row138-device.md) · [One-bank LDS](gfx90a-k1-single-lds.md) · [MI210 one-bank GPU comparison](gfx90a-k1-single-bank-lds-device.md) · [64-bit LDS publication](gfx90a-k1-lds-write64.md) · [Guarded wide A](gfx90a-k1-wide-a-write64.md) · [K-contiguous LDS B](gfx90a-k1-k-major-b.md) · [Paired 128-bit LDS reads](gfx90a-k1-paired-read128.md) · [Bounded panel offsets](gfx90a-k1-paired-offset32.md) · [Fixed output loop](gfx90a-k1-output-unroll.md) · [Per-fragment accumulators](gfx90a-k1-fragment-phi.md) · [Rotating operand registers](gfx90a-k1-rotate-queue.md)

## gfx1250 grouped GridBased

Eight pinned four-wave 32×32 rows reuse grouped routing, WMMA and output.
Both C/D formats and all four operand layouts passed CPU comparison on
packed and external launches. The K/K HSS kernel also accepts per-record
device-scalar alpha. The paired K/N HSS device recipe uses the pinned original
and checks both routes before timing. Its CPU counts identify scalar operand
loads as the main cost in the current LLVM code. Three opt-in Tensor DMA
settings progressively reuse B and then A and B across WMMA operations.
The separate 192-workgroup K1024 fixture measures larger dispatches
using the same writer image and launch routes.
[Catalog and correctness](gfx1250-gridbased-grouped.md) · [Scalar device comparison](gfx1250-gridbased-grouped-device.md) · [Complete-depth staging](gfx1250-gridbased-grouped-complete-depth.md) · [Cooperative A and B](gfx1250-gridbased-grouped-cooperative-a.md) · [Tensor DMA CPU proof](gfx1250-gridbased-grouped-tensor-dma.md) · [192-workgroup CPU matrix](gfx1250-gridbased-grouped-throughput.md) · [DepthU loop](gfx1250-gridbased-grouped-depth-loop.md) · [Two-bank overlap](gfx1250-gridbased-grouped-two-bank-overlap.md) · [K/K Tensor DMA](gfx1250-gridbased-grouped-kk-tensor.md) · [FP16 C/D Tensor DMA](gfx1250-gridbased-grouped-hhs-tensor.md) · [K-tail Tensor DMA](gfx1250-gridbased-grouped-device.md#compare-k-tail-tensor-dma-on-the-kn-hhs-row) · [Spatially clipped Tensor DMA](gfx1250-gridbased-grouped-device.md#compare-spatially-clipped-tensor-dma-on-the-kn-hhs-row) · [K/K spatial DMA](gfx1250-gridbased-grouped-device.md#compare-spatially-clipped-tensor-dma-on-the-kk-hhs-row) · [M/K and M/N spatial DMA](gfx1250-gridbased-grouped-device.md#compare-spatially-clipped-tensor-dma-on-the-mk-and-mn-hhs-rows) · [FP32 output and device-alpha DMA](gfx1250-gridbased-grouped-device.md#compare-spatially-clipped-tensor-dma-on-the-four-hss-layouts) · [256×128 spatial clipping and vector output](gfx1250-gridbased-grouped-device.md#compare-spatial-clipping-and-vector-output-on-the-256128-kn-hss-row) · [M/K and M/N FP16 C/D Tensor DMA](gfx1250-gridbased-grouped-hhs-m-contiguous.md) · [M/K and M/N Tensor DMA](gfx1250-gridbased-grouped-device.md#compare-the-mk-and-mn-hss-rows) · [256×128 K/N HSS](gfx1250-gridbased-grouped-device.md#compare-the-256128-kn-hss-row) · [Aligned vector output](gfx1250-gridbased-grouped-device.md#compare-native-wmma-orientation-and-guarded-cd-vectors)

## Grouped operand staging on gfx942

One 16×16 HSS row can compare scalar, wide A, wide B and wide A+B at
prefetch depths 0, 1 and 2 using the same launch packet and reducer.
CPU replay checks both launch routes, alignment fallbacks and output
against the original. Device timing remains pending.
[Rotate the grouped operand registers](gfx942-k1-register-rotation.md) · [Matched K1024 device comparison](gfx942-k1-register-rotation-long-k.md) · [Prefetch alternatives](gfx942-k1-prefetch.md) · [A-only staging](gfx942-k1-a-only.md) · [Device commands](gfx942-k1-four-device.md)

## Deeper gfx942 MFMA16 tiles

Sixteen tiles at DepthU64 and a 64×64 tile at DepthU128 reuse the same
LDS staging and MFMA16 reduction. The 408 linked binaries passed
2,040 numerical and padding checks. Sixteen distinct requests cover
130 additional real YAML rows. Four original writer kernels matched
all 33 argument records and the complete numerical replay logs.
[Deep gfx942 report](gfx942-deep-mfma16.md)

## gfx950 Stream-K launch profiles

The optional row 162 wide-load panel of 64 K elements uses the same
workspace and output protocol. On the dense CPU trace it issues fewer
instructions and uses more registers than the 32-element control.
[Instruction counts and four-arm timing commands](gfx950-stream-k-row162-panel64.md) · [Fragment accumulators and five-arm timing commands](gfx950-stream-k-row162-fragment-phi.md) · [Transposed B reads and three-arm timing](gfx950-stream-k-row162-transpose.md) · [Dense global B offset arm](gfx950-stream-k-row162-narrow-global-b.md) · [A LDS padding and the three-arm timing commands](gfx950-stream-k-row162-a-lds-padding.md) · [One versus two prefetched panels](gfx950-stream-k-row162-prefetch-depth.md) · [Rotate the two operand register sets](gfx950-stream-k-row162-register-rotation.md) · [Bound both operand offsets and compare with rotation](gfx950-stream-k-row162-bounded-a.md) · [Reuse one tile-local LDS A address](gfx950-stream-k-row162-lds-a-offsets.md)

The A padding arm replaces two 64-bit LDS reads with a 128-bit read
where the old padding left a fragment eight-byte aligned. It uses
3,840 more LDS bytes per workgroup. Both variants pass CPU replay.
The timing recipe measures both against the same writer image.

The one-panel prefetch arm uses the same A padding and operand layout.
It removes a loop-backedge block of register copies and reduces
dense CPU replay instructions by 12.5–13.5%. The corresponding GPU
comparison retains both prefetch choices.

The register-rotation arm preserves two-panel lookahead and
reduces CPU replay instructions by 15.5–17.5% against regular A32
prefetch 2. The GPU timing cohort includes all three LLVM schedules.

The first three explicit 160×32 profiles share the traversal, staging, reduction
and output builders. They cover one tile per workgroup, persistent
whole tiles and one tile split across two workgroups. The two-workgroup
test compares FP32 workspace values as well as the final output and
checks that alpha and beta run once. Six linked images passed 24
numerical launches and 16 rejected-packet checks. These profiles use
the original 216-byte version-3 argument packet.
[Whole-tile report](gfx950-stream-k-whole-tiles.md) · [Two-workgroup report](gfx950-stream-k-tree-pair.md) · [Linked results](gfx950-stream-k-results.tsv)

Two more explicit profiles use eight XCD queues. One assigns whole
tiles to workgroups and the other folds two partials for one tile.
Both retain the 216-byte packet. The whole-tile profile passed two
launches per workload with the same queue memory. The two-partial
profile also checked workspace ordering using a cancellation case.
[Dynamic whole-tile report](gfx950-stream-k-dynamic.md) · [Dynamic pair report](gfx950-stream-k-dynamic-pair.md) · [Artifact and replay hashes](dynamic-stream-k-and-gfx90a-k1.tsv)

### Catalog selection for gfx950 Stream-K

The first explicit YAML selections reuse the 160×32 scalar profiles and
preserve their assembly and linked code objects byte for byte in both
LTO builds. These are the DepthU32 and DepthU64 schedules for the pinned
`gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml` catalog at
`507324fffa540b53e9e2d4da45ddce57742c5417` (SHA-256
`63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d`).

| Solution index | DepthU | Parts | Independent CPU replay against the original writer |
| --- | ---: | ---: | --- |
| 31 | 32 | 2 | Nine cases for partials, output and buffer checks |
| 31 | 32 | 3 | Three cases for ordered folding, output and buffer checks |
| 111 | 64 | 3 | Four cases including batched K tails and a nonuniform grid |

Every pair uses the writer's 41 argument records in a 216-byte packet.
The inspector reports the selected schedule and launch metadata. The
caller supplies the all-split packet, including queue, workspace and
arrival counters. Device timing for rows 31 and 111 is pending.
[Two-part replay](gfx950-stream-k-split2.md) · [Three-part DepthU64 replay](gfx950-stream-k-split3-depth64.md)

The BSS catalog's row 162 reuses the four-part profile with BF16 inputs
and FP32 output. Both device LTO builds match the original writer's
workspace and D results in CPU replay. [BSS row 162](gfx950-stream-k-bss-row162.md) · [Packed BSS row 175](gfx950-stream-k-bss-row175.md)

Seven 32×32 DepthU128 profiles reuse the same four-part workspace and
ordered fold across all four operand layouts. FP16 and BF16 inputs
use FP32 output. Both LTO builds match the native workspace planes
and D. Four-part selection now accepts 15 of the 1,656 rows in these
eight pinned Origami catalogs. The new 96×32 profiles stay outside
selection because they spill scalar registers.
[32×32 operand layouts](gfx950-stream-k-32x32-layouts.md) · [Named 32×64 comparison](gfx950-stream-k-32x64-benchmark.md) · [Mixed BF16 paired comparison](gfx950-stream-k-bbs-mixed-benchmark.md) · [BF16 operand layouts](gfx950-stream-k-bbs-operand-layouts.md)

HHS rows 161 and 174 reuse the FP32 partial workspace and ordered
four-part fold. Both read FP16 C and write FP16 D. Row 161 stores one
value per workspace group and row 174 stores two. Both device LTO
builds reproduce the native FP16 output.
HSS rows 169 and 158 reuse the scalar LDS loader for K-contiguous B.
Row 158 makes M contiguous for A. Both LTO modes match native D and
FP32 partials. [HSS row 169](gfx950-stream-k-hss-row169.md) · [HSS row 158](gfx950-stream-k-hss-row158.md) · [Device correctness](gfx950-stream-k-layout-device.md) · [Named FP16-output 32×32 and 32×64](gfx950-stream-k-n32-hhs.md) · [Eight named 32×64 HSS/BSS layouts](gfx950-stream-k-n64-layouts.md) · [32×64 HHS width-four workspace profiles](gfx950-stream-k-hhs-packed-n64.md)
HHS row 165 reuses the four-value workspace layout for a 128×32 tile
and the existing FP16 C/D path. [HHS row 165](gfx950-stream-k-hhs-row165.md)

An opt-in workspace variant for that row uses vector loads and stores
with lane shuffles. It matches the scalar fold, flags and typed output.
The emitted shuffle and wait counts also rise, so the recipe compares
both generated kernels with the pinned writer on hardware.
[Vector workspace evidence](gfx950-stream-k-hhs-workspace-vector.md) · [Device check](gfx950-stream-k-hhs-workspace-device.md)

The quad-permute option keeps the same 128-bit loads and stores and
reduces static wait sites by 121 in each LTO build. All previous assembly snapshots stay exact,
and the new arm matches native D and workspace. The four-arm recipe measures this
option and the DS-permute version on the same inputs.
[Quad-permute evidence and commands](gfx950-stream-k-hhs-workspace-quad.md)

[HHS row 161](gfx950-stream-k-hhs-row161.md) · [HHS row 174](gfx950-stream-k-hhs-row174.md) · [Typed device check](gfx950-stream-k-typed-device.md)

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$catalog" --stream-k-parts 3
"$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" --output "$out/row111.s" \
  --solution-index 111 --stream-k-parts 3
ctest --test-dir "$build" -R '^llvm-k0-gfx950-stream-k' --no-tests=error --output-on-failure
```

The grouped gfx950 solution at production index 478706 uses a version 2
launch packet. Its 144-byte size matches the standalone version 3
packet, but its field at byte 32 is the D pointer where the standalone
kernel expects A. Catalog geometry and launch compatibility therefore
have separate checks. [Packaged K1 ABI comparison](grouped-k1-production-abi.tsv)
The opt-in K1 v2 profile has an independent raw comparison for both grouped routes.
The K/N FP32-output case also has a device correctness command that checks
the shipped and LLVM images with identical packed and external records.
[Run the pinned v2 comparison](gfx950-grouped-release-v2.md). [Run the FP16-output v2 comparison](gfx950-grouped-release-v2-hhs.md). [Run the K/K, M/N and M/K v2 comparisons](gfx950-grouped-release-v2-layouts.md).

All four named gfx1250 HHS 256×128 layouts share the Tensor DMA loop,
FP16 C/D and host alpha. Both LTO builds match the pinned originals on
packed and external CPU replay, including odd-pitch fallback and
clipped K129.
[K/N](gfx1250-k1-kn-hhs-row0.md) · [M/K](gfx1250-k1-mk-hhs-row0.md) · [M/N and K/K](gfx1250-k1-mn-kk-hhs-row0.md)

The named gfx1250 ordinary K/N 256×128 HSS profile uses the same
four-wave WMMA tile with DepthU64 and scalar operand staging. Its
176-byte launch and exact, batched edge, and epilogue results match
the pinned native kernel in CPU replay. [Ordinary K/N row 0](gfx1250-k0-ordinary-kn-row0.md)

The same scalar builder accepts M/N and M/K ordinary layouts at that
geometry and depth. Both match the corresponding pinned writer for full
tiles, edges, K tails, and zero-alpha and zero-beta launches.
[Ordinary M/N and M/K row 0](gfx1250-k0-ordinary-mn-mk-hss-row0.md)

The K/K scalar profile completes the four ordinary storage layouts at
this tile and depth. It exercises the native per-row alpha vector and
device-scalar alpha modes through the same 176-byte argument layout.
[Ordinary K/K row 0](gfx1250-k0-ordinary-kk-hss-row0.md)

The ordinary M/N profile carries the same paired Tensor DMA publisher
to M-contiguous A. Its aligned tile matches the pinned writer in CPU
replay and issues 44–47% fewer modeled instructions than scalar LLVM.
[Ordinary M/N DMA proof](gfx1250-k0-mn-hss-row0-tensor-dma.md)

The opt-in ordinary K/N Tensor DMA profile uses the existing paired
publisher on full aligned tiles and scalar staging for tails, edges,
or incompatible alignment. Both LTO builds match the pinned writer.
[DMA address checks and CPU model counts](gfx1250-k0-kn-hss-row0-tensor-dma.md) · [Verify all three images on gfx1250](gfx1250-k0-kn-hss-row0-tensor-dma.md#verify-the-three-images-on-gfx1250)

The original writer and standalone generator both emit version 3 for
gfx942 HSS solution 6. All 29 launch argument records match. Both linked
kernels passed the same 12 positive and four deliberately invalid
grouped launches, including the packed and external argument routes.
[gfx942 writer comparison](gfx942-k1-writer-v3.tsv)

Two named gfx942 HHS row 35 profiles store either A or B as scaled FP8
and the other matrix as FP16. Both share the 160-byte grouped launch,
140-byte packed records, 196-byte external records and the same operand
widening and output builders. In both LTO modes, each profile matches
its original image in CPU replay on packed and external launches,
including a batched K tail.
[FP8 on A](gfx942-k1-fp8-a-row35.md) · [FP8 on B](gfx942-k1-fp8-row35-named.md)

Both 32×16 profiles also match the same-side native row 258 through
the two grouped routes. The native row changes SourceSwap and the store
schedule. The generated profiles retain their row 35 assembly and
launch fields. [Row 258 native and LLVM receipts](gfx942-k1-fp8-row258-native.tsv)

The 32×16 comparisons also cover distinct record-level A/B and M-row
scales, FP16 and FP32 bias, ReLU and Clamp. A late mutation changes the
second record's activation and leaves the first record and guards intact.
[Mixed epilogue fixtures and proof](gfx942-k1-fp8-epilogue.md)

The 304-CU gfx942 verify-only commands compare the FP8-on-A and
FP8-on-B row 35 writer and LLVM kernels using identical 160-byte
launch buffers. Each comparison checks exact FP16 output and guards
after the HIP launches.
[Device setup and exact commands](gfx942-k1-fp8-row35-device.md)

The same grouped FP8 launch and output code also builds 64×16 DepthU64
profiles for FP8 on either side. Each compares against both native
SourceSwap settings through packed and external records in both LTO modes.
[64×16 DepthU64 comparison](gfx942-k1-fp8-64x16.md)

The same FP8 builders also generate 16×16 DepthU32 kernels with B
contiguous along N. Both FP8 placements match their pinned originals
with packed and external records, including active epilogue fields.
[16×16 M/N comparison](gfx942-k1-fp8-16x16-mn.md)

The same 16×16 M/N profiles support DepthU64 and DepthU128 on both
FP8 sides. Both grouped routes also match the native active epilogue
at each depth. [Deeper 16×16 M/N cases](gfx942-k1-fp8-16x16-mn-deep.md)

The 16×64 M/K profiles reuse the same FP8 projection and split their
output columns across four waves. Both match native FP16 results on
full tiles and on batched tails crossing both tile axes.
[16×64 M/K row 40](gfx942-k1-fp8-16x64-mk.md)
The same 16×64 request factory covers the DepthU32 row 7 on both
FP8 operand sides. The smaller panels halve generated LDS use.
[16×64 M/K DepthU32](gfx942-k1-fp8-16x64-mk-depth32.md)
The same builder also covers pinned DepthU32 and DepthU128 solutions
on both operand sides. The DepthU128 code uses scalar register spills
through vector lanes and has zero private scratch. [DepthU32 and DepthU128](gfx942-k1-fp8-64x16-depths.md)

## Ordinary gfx950 tiles drawn from Origami geometry

The 256-thread MFMA32 K0 builder derives a wave's fragment grid from the
tile dimensions. It handles 34 shapes with axes from 32 to 256 elements.
Each axis is a multiple of 32, with at most eight fragments along either
axis and sixteen fragments per wave.

| CPU sweep | Linked binaries | Correctness launches |
| --- | ---: | ---: |
| Sixteen tiles with both axes from 32 to 128, four layouts, three prefetch choices, both LTO settings | 384 | 1,920 |
| Eighteen larger tiles, prefetch 2 and representative alternate layouts, both LTO settings | 48 | 240 |

Both sweeps checked the linked launch ABI and repeatability. The
rocJitsu fixtures compare against GEMM computed on the CPU and check
destination padding. The 216 pinned larger Origami rows all request
Stream-K 5. The named kernels reuse their geometry for ordinary GEMM,
and the catalog loader rejects those Stream-K launch requests.
[Tile results](origami-layouts.tsv) · [Larger tile report](origami-larger-preflight.md) · [Stream-K rejection receipts](origami-larger-streamk-rejections.tsv)

## Catalog coverage

An audit of 164 production Equality and GridBased catalogs checked 5,749
source rows. Mapping BF16 A/B and C/D adds two source rows that select
one distinct gfx90a kernel per LTO mode. All eleven selected source rows
generate the same assembly, relocatable object and linked image as their
named requests. The nine prior rows kept their exact bytes.

| Target | Rows inspected | Before BF16 mapping | After BF16 mapping | Current inspector |
| --- | ---: | ---: | ---: | ---: |
| gfx90a | 1,450 | 3 | 5 | 23 |
| gfx942 | 2,719 | 3 | 3 | 166 |
| gfx950 | 1,580 | 3 | 3 | 3 |
| Total | 5,749 | 9 | 11 | 192 |

The current gfx942 count adds 130 deeper MFMA16 rows, 16 FP8 rows
and one preshuffled-A row. FP8 emission requires the version-3
option matching the 136- or 192-byte packet reported by inspection.
Ten gfx90a MFMA 32×32×8 rows select four shared 64×128 and 128×128
configurations with the explicit 136-byte v3 packet. The CPU replay
uses each row's original workgroup mapping and stagger values.
[MFMA32 configuration and replay evidence](gfx90a-mfma-32x32x8.md)

The three gfx90a narrow split-K rows require an explicit workspace
option and sit outside the default count. Two of those rows share the
same generated kernel.
[Preshuffled-A YAML proof](gfx942-preshuffled-a-yaml.tsv) · [Two-plane YAML proof](gfx90a-fixed-two-split-yaml.tsv)

The sample uses ROCm/rocm-libraries source commit
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Paths in the receipts are
relative to
`projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full`.
It includes files up to 4,000,000 bytes in the HSS, HHS, BSS and BBS
families from Aldebaran 104CU and 110CU, native gfx942 Aquavanjaram, and
the base gfx950 catalogs. The file filter excludes names tagged `GG`.
The row validator still checks grouped and batching flags. Both LTO
builds used host Clang 20.1.2 and AMD LLVM 22.0.0git from ROCm 7.2.4
at commit `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

Of the 1,017 uniform BF16 rows previously blocked on precision, 573
reach the narrow C/D split condition and 321 reach the tile condition.
Two pass. The other 121 request features such as swizzles and auxiliary
output. The 902 mixed FP16 and Float8 FNUZ rows still require a
separate input path. The earlier ten-catalog, mostly Origami audit
remains separate from this sample.
[Exact K0 sample and file hashes](k0-catalog-source-scope.tsv) ·
[K0 assembly and CPU replay results](k0-catalog-native-results.tsv) ·
[Earlier Origami sample](k0-catalog-coverage.tsv)

The two real gfx90a BBS index-0 rows select identical bytes within each
LTO mode. The simulator ran five buffer-checked GEMM cases per mode and
caught an intentionally misencoded input. The 176-byte standalone K0
argument layout is recorded in the K0 receipt.

Grouped K1 admits six real gfx942 HSS/HHS FreeSize source rows under the
explicit `standalone-v3` launch ABI. The tiles are 16×16, 32×16 and 32×32
at indices 0, 2 and 6 in each source catalog. Assembly, object and linked
bytes match their named requests in each LTO build. The twelve image
checks cover 144 successful GEMMs and detect 48 deliberately malformed
records. The original writer ABI and packed and external launch
comparisons cover HSS index 6.
[Exact K1 catalogs and CPU replay results](k1-gfx942-catalog-native-results.tsv) ·
[Original writer comparison](gfx942-k1-writer-v3.tsv)

The deeper grouped configurations reuse the 16×16, 32×16 and 32×32
MFMA16 geometry. A-K/B-N operand routing and both launch record formats
continue to use the same builders. The added 18 rows include full
DepthU64 and full and compact DepthU128, each with FP16 and FP32 C/D.
Both LTO modes match the original writer on packed and external launches.
[Full DepthU64](gfx942-k1-full-depth64.md) · [Full and compact DepthU128](gfx942-k1-depth128.md)

The 64×16 and 16×64 configurations add 24 grouped rows at DepthU32,
DepthU64 and DepthU128, with six rows per C/D type in each packet format.
Both launch routes match the original writer in CPU replay. LLVM uses
more vector registers in this sample and emits scalar operand loads.
The hardware runtime comparison is still open.
[DepthU32 and DepthU64](gfx942-k1-wide.md) · [DepthU128](gfx942-k1-wide-depth128.md)

The 16×16 gfx942 K1 HSS request has an explicit 128-bit operand staging
setting. CPU traces checked when the wide path runs and when base alignment,
stride or tails select scalar loads. The default assembly is byte-identical.
[128-bit staging experiment](gfx942-k1-register128.md) · [Hardware correctness and timing commands](gfx942-k1-register128-device.md)

The B-only option also uses 128-bit loads on the gfx942 16×16 HSS
geometry. Its B axis is contiguous in N, so it reuses the existing LDS
write layout. The matched hardware comparison includes native, scalar,
B-only and the existing A+B option.
[Correctness evidence](gfx942-k1-b-only.md) · [Four-arm commands](gfx942-k1-four-device.md)

The 32×32 gfx90a K1 HSS K/K request uses the same 128-bit staging
guard for A. Consecutive B slots in LDS have strided global addresses
in this layout, so B uses scalar loads. Both LTO builds match the
pinned original with the same inputs and grouped launch routes.
[gfx90a staging evidence](gfx90a-k1-register128.md) · [MI210 commands](gfx90a-k1-register128-device.md)

Two further gfx90a K1 options change who loads B. Each active loader
reads eight adjacent K values and publishes them to the existing LDS
indices. This keeps the reduction's reads and launch ABI intact.
The B-only and A+B options add LDS writes. GPU timing will show the
cost of those writes against the wider global loads.
[Instruction and correctness evidence](gfx90a-k1-b-wide.md) · [Five-arm MI210 recipe](gfx90a-k1-five-device.md)

The same staging paths use zero, one or two blocks of prefetch. Each
hardware run compares native, scalar, A-only, B-only and A+B at one
prefetch depth on the same inputs. The recipe identifies each timing
cohort by depth and LTO mode.
[Prefetch 0 evidence](gfx90a-k1-pgr0.md) · [Prefetch 1 evidence](gfx90a-k1-pgr1.md)

The gfx90a grouped audit covers 16 files and 2,200 rows. One HSS row
selects the 32×32 K/K operand configuration with the original 144-byte
version-3 packet. Both LTO binaries reproduce the writer's packed and
external routes in 12 CPU scenarios and catch four deliberately
invalid records.
[gfx90a grouped selection and replay](gfx90a-k1-catalog.md)

Run the same hashed sample against a new generator build from the
codegen component. Use the pinned ROCm Libraries source for
`$source_root`. For grouped GEMM, use `--mode k1` and the
`k1-gfx90a-catalog-source-scope.tsv` sample.

```bash
python3 -B bench/catalog_coverage.py --program "$build/generator-llvm-ordinary" \
  --source-root "$source_root" --mode k0 \
  --sample bench/results/llvm-coverage-20261219/k0-catalog-source-scope.tsv > "$out/catalog-audit.json"
```

```bash
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$k0_catalog"
"$build/generator-llvm-ordinary" --inspect-k1-yaml "$k1_catalog"
"$build/generator-llvm-ordinary" --emit-k1-yaml "$k1_catalog" \
  --output "$out/k1-from-catalog.s" --launch-abi standalone-v3 --solution-index 6
ctest --test-dir "$build" --output-on-failure \
  -R '^(llvm-k0-yaml-prefetch|llvm-k1-gfx942-catalog)$'
```

## Reproduce the operand-layout sweep

Use the pinned [rocJitsu build](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu).
Set `sim` to the functional configuration matching the target and set
`vm.target` to that target. For gfx1100, configure the generator with
device LTO off. Run from the codegen component.

```bash
python3 -B bench/verify-operand-layouts.py \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" --target "$target" \
  --output "$out/layout-$target"

# Example for BF16 A/B and BF16 C/D on a CDNA target.
python3 -B bench/verify-operand-layouts.py \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" --target "$target" \
  --base-tiles-only --precision bf16 bf16 --output "$out/bbs-$target"

# Use a gfx950 simulator profile and a generator configured for scalar staging.
python3 -B bench/verify-operand-layouts.py \
  --generator "$build/generator-llvm-ordinary" --llvm-bin "$LLVM_BIN" \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" --sim "$sim" --target gfx950 \
  --origami-large-tiles --output "$out/origami-large"
```

[GPU campaign and outstanding device results](../k0-k1-gpu-shortlists-20261218/README.md)

## Source coverage added after the initial sweep

Eight gfx90a 256×128 rows share two MFMA32 requests that use private
scratch. The opt-in rocJitsu queue provisions scratch with bounds
checking enabled. [Scratch fixture and catalog evidence](gfx90a-scratch-queue.md)

The 64×32 and 32×64 FP16 C/D configurations add 16 DepthU128 catalog
rows using the same MFMA16, LDS staging and epilogue builders. The
32×64 replay also verifies an eight-XCC launch and five-workgroup prefix.
[64×32 evidence](gfx942-64x32-depth128-hhs.md) · [32×64 evidence](gfx942-32x64-depth128-hhs.md)

All-split and mixed profiles use the same loop for two FP32 partials per
split tile. Replay checks both partials, final D and arrival counters.
[All-split report](gfx950-stream-k-split2.md) · [Mixed report](gfx950-stream-k-mixed-split2.md) · [Artifact hashes](stream-k-split2-artifacts.tsv)

The two K-contiguous gfx90a grouped kernels at DepthU32 share the same GEMM code. The HHS row
reuses K1's FP16 output and gives the existing C and D addresses FP16
metadata, with the same 144-byte layout. The packed and external route
checks preserve the argument records and their guards.
[Grouped FP16 proof](gfx90a-k1-hhs.md)

Ordered Stream-K reduction preserves the writer's FP32 addition order
across three partials. The same builders handle DepthU32 and DepthU64.
A separate replay exercises active scale, FP32 bias, ReLU and beta, and
alpha zero with null A and B, across whole, split and mixed schedules.
[Ordered fold](gfx950-stream-k-split3.md) · [DepthU64](gfx950-stream-k-split3-depth64.md) · [Epilogue](gfx950-stream-k-epilogue.md) · [Binary hashes](stream-k-split3-artifacts.tsv)

The 160×32 DepthU128 profiles keep the writer's launch partition while
staging K in smaller blocks. Both part counts match the writer in CPU
replay. The linked descriptors use 13,188 bytes of padded LDS and zero
scratch. Compact LDS uses 12,292 bytes and passes the same checks.
[DepthU128 evidence](gfx950-stream-k-depth128.md) · [Artifact hashes](stream-k-depth128-artifacts.tsv)

DepthU64 adds two gfx90a grouped catalog rows, bringing that sample to
four of 2,200. Both reuse the existing K1 builders.
[Grouped DepthU64 evidence](gfx90a-k1-depth64.md) · [Linked hashes](gfx90a-k1-depth64-linked.tsv)

[Next catalog candidates and open checks](next-catalog-coverage.md)

The final generator also reproduced the complete assembly for every
previously accepted row in the audit, 396 comparisons across the two
LTO builds. [Per-row assembly hashes](catalog-existing-assembly-parity.tsv)

Two further gfx90a HSS catalog rows select the existing A-free K1
builders with B contiguous along K or N. Both selected binaries match the prior
CPU-tested named artifacts in each build.
[A-free HSS report](gfx90a-k1-a-free-hss.md) · [Linked hashes](gfx90a-k1-a-free-linked.tsv)

The matching two HHS rows reuse the same A-free builders with FP16
C and D pointer metadata. The linked packets match all 29 original
launch records and the packed and external CPU replays in both LTO builds.
[A-free HHS report](gfx90a-k1-a-free-hhs.md)
