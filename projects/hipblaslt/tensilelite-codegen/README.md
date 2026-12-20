# TensileLite K0 code generation

[K0 and K1 GPU campaign status and run instructions](bench/results/k0-k1-gpu-shortlists-20261218/README.md)

This standalone CMake project builds the gfx950 K0 generator and C++ probes. Use GCC or Clang with C++20 support. The CPU assembly checks use LLVM 20.1.2 `llvm-mc` and `llvm-readobj`. The tests read K0 and the shared batch inputs from `tests/fixtures/`.

From a ROCm Libraries checkout, configure an out-of-tree build and run the tests.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B /tmp/tensilelite-codegen-build -DBUILD_TESTING=ON
cmake --build /tmp/tensilelite-codegen-build
ctest --test-dir /tmp/tensilelite-codegen-build --no-tests=error --output-on-failure
```

Pass `-DTL_LLVM_MC=/path/to/llvm-mc` and `-DTL_LLVM_READOBJ=/path/to/llvm-readobj` when the pinned tools are outside the search path. CTest's `codegen-sibling-checkpoint` compares eighteen generated assembly and object files with the hashes for the configured compiler. It also verifies the saved input fixture hashes and records the product revision when the sibling project is clean.

Generate and assemble the complete K0 GEMM in a fresh directory. `--emit-k0` selects solution zero from the pinned K0 request. It writes one assembly file and refuses to replace an existing output.

```sh
build=/tmp/tensilelite-codegen-build
out=$(mktemp -d)
"$build/generator" --emit-k0 "$out/kernel.s"
llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$out/kernel.s" -o "$out/kernel.o"
ctest --test-dir "$build" -R '^k0-(composition|repeatability)$' --no-tests=error --output-on-failure
```

`k0-composition` checks the region order, descriptor, argument metadata and assembled object. `k0-repeatability` compares assembly and validation artifacts across three fresh CLI processes and three generations in one process.

Run the independent whole-file K0 gate with the same CPU build.

```sh
ctest --test-dir "$build" -R '^k0-exact-parity$' --no-tests=error --output-on-failure
```

CTest runs the span map, composition and repeatability prerequisites before exact parity. The exact check launches the CLI in a fresh directory and compares the complete `kernel.s` file with the pinned original. The report records the relative path, zero-based offset, and expected and actual byte or end of file for a difference.

The application selects its typed K0 configuration through either file command. Run the preparation check to compare both outputs with the pinned bytes.

```sh
"$build/generator" --emit-config k0 --output "$out/configured-kernel.s"
ctest --test-dir "$build" -R '^k0-configuration-preparation$' --no-tests=error --output-on-failure
```

Select K1 through the same application entry point. It uses a 16×16 macro tile, 64 work items
and 196-byte grouped records. The independent whole-file test checks K1's pinned assembly, and
the repeatability test compares each request's assembly and object across three fresh processes.
The configuration test also interleaves both requests in one process.

```sh
"$build/generator" --emit-config k1 --output "$out/k1.s"
ctest --test-dir "$build" -R '^(kernel-configuration-test|k1-exact-parity|k0-k1-repeatability)$' --no-tests=error --output-on-failure
```

K0 and the ordinary 16×16 control use the same generator. The control selects a 16×16 macro
tile and a 16×4×1 workgroup while keeping K0's 176-byte launch layout. The generator derives
6,400 LDS bytes and the control's staging, read-offset and scratch register ranges from that
configuration. The whole-file test compares three fresh generations with the original writer's
control assembly and checks their gfx950 objects.

```sh
"$build/generator" --emit-config k0-16x16 --output "$out/k0-16x16.s"
ctest --test-dir "$build" -R '^(kernel-configuration-test|k0-16x16-exact-parity)$' --no-tests=error --output-on-failure
```

## Standalone LLVM code generation

Build with the LLVM 20.1.2 AMDGPU development headers and shared library.
For K0, LLVM lowers the full-tile split-count region from unsigned division,
remainder, and control flow in IR. The C++ generator binds the block's inputs,
outputs, and scratch registers to its K0 register layout. LLVM's assembly
becomes part of K0, with the same kernel symbol, argument layout, and resource
descriptor as the original.

The CPU checks execute the emitted arithmetic against an integer reference,
assemble the complete kernel, and verify the launch ABI and all bytes outside
the split-count region. K1 and the 16×16 control retain their whole-file
comparisons.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" -DTL_ENABLE_LLVM_CODEGEN=ON
cmake --build "$build"
"$build/generator" --emit-k0-stdout > kernel.s
ctest --test-dir "$build" --no-tests=error --output-on-failure
```

For a nonstandard LLVM installation, set `TL_LLVM_INCLUDE_DIR` to the directory
holding `llvm` and `llvm-c` and `TL_LLVM_LIBRARY` to the full path of the
shared library. An LLVM build reports a generation error if lowering exceeds
the block's scratch registers or emits operations outside its arithmetic and
local branch contract.

## K0, K1 and the 16×16 control built with ROCm LLVM

`generator-llvm-ordinary` uses one typed generation API and shares the argument
routing, tile traversal, reduction, and output builders across K0, K1 and the
16×16 control. K1 supplies its existing 29-field, 144-byte launch layout,
196-byte external grouped record stride, and 16×16 tile configuration. Its
64-thread workgroup uses two-block prefetch and 6,528 bytes of LDS when LDS
staging is enabled. The ROCm 7.2.4 LLVM 22 SDK supplies the AMDGPU backend and
optimization libraries.

```sh
cmake -S projects/hipblaslt/tensilelite-codegen -B "$build" \
  -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
  -DTL_LLVM_CONFIG="$amd_llvm_sdk_bin/llvm-config" \
  -DTL_LLVM_MC="$reference_llvm_tools_bin/llvm-mc" \
  -DTL_LLVM_READOBJ="$reference_llvm_tools_bin/llvm-readobj" \
  -DTL_LLVM_ORDINARY_MC="$amd_llvm_tools_bin/llvm-mc" \
  -DTL_LLVM_ORDINARY_READOBJ="$amd_llvm_tools_bin/llvm-readobj" \
  -DTL_LLVM_LLC="$amd_llvm_tools_bin/llc"
cmake --build "$build" --target generator-llvm-ordinary llvm-ordinary-model llvm-k0-routing-test
"$build/generator-llvm-ordinary" --emit-config k0 --output "$out/k0.s"
"$build/generator-llvm-ordinary" --emit-config k1 --output "$out/k1.s"
"$build/generator-llvm-ordinary" --emit-config k0-16x16 --output "$out/16x16.s"
ctest --test-dir "$build" -R '^llvm-(ordinary|k0-routing)' --no-tests=error --output-on-failure
```

The kernel test assembles all three outputs and checks the original launch ABI,
compiler resource declarations, and repeatability. The AOT x86 model exercises
the same argument, traversal, operand-load and output builders with a CPU
model of the MFMA lanes. It compares the resulting matrices with an independent
scalar GEMM. The test uses `TL_LLVM_LLC` and `TL_HOST_LINKER` to compile the
host fixture ahead of time. Use `TL_LLVM_INCLUDE_DIR` and `TL_LLVM_LIBRARY`
with the LLVM 20.1.2 shared library to replay the earlier pilot. The split-count
fragment target has its own LLVM 20.1.2 pin. For the full standalone test suite,
point `TL_LLVM_MC` and `TL_LLVM_READOBJ` at LLVM 20.1.2 to reproduce the
saved native object bytes.

### K0 solution YAML

With the LDS builders enabled, the standalone generator selects a record from
a gfx950, gfx90a, or gfx942 YAML catalog by `SolutionIndex`, defaulting to 0.
It reads the tile,
workgroup, matrix instruction, wave size, reduction depth and
`PrefetchGlobalRead` from that record, with missing fields inherited from
`DefaultSolution`. When a `ProblemType` is present, the reader checks for
ordinary strided-batched GEMM with matching FP16 or BF16 inputs, FP32
accumulation, matching C/D formats and supported operand index assignments. A can be contiguous along K
(`Alik`) or M (`Ailk`). B can be contiguous along N (`Bjlk`) or
K (`Bljk`). An explicit `ISA` must agree with the catalog architecture, and
the effective `StreamK` value must be 0. Generation targets the catalog's
`ArchitectureName` unless a caller supplies `--target`. The C++ K0
application supplies the launch layout and applies its LLVM staging policies.
The reader reports the number of YAML fields it skipped.

```sh
cmake --build "$build" --target generator-llvm-ordinary
"$build/generator-llvm-ordinary" --emit-k0-yaml "$k0_solution_yaml" --output "$out/k0-from-yaml.s"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx950_hhs_yaml" --output "$out/k0-f16-cd.s" --solution-index 0
```

Index 0 of the gfx90a Aldebaran GridBased catalog
`aldebaran_Cijk_Alik_Bjlk_HSS_BH_Bias_HAH_SAV.yaml` selects the 32×32 K0
configuration with `PrefetchGlobalRead: 2`. Its default output matches the
named configuration with `--target gfx90a --prefetch 2`.

The reader maps uniform FP16 or BF16 A/B to the corresponding instruction
path. C and D must share a storage format. With FP16 or BF16 C/D, the
solution must resolve to `GlobalSplitU: 1` after applying the selected
record over `DefaultSolution`. The launcher supplies C/D buffers in the
catalog's format and an encoded split count of 1.
Index 0 of the gfx950 Equality catalog
`gfx950_Cijk_Alik_Bjlk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml` uses that format.
The gfx942 Aquavanjaram Equality catalog
`aquavanjaram_Cijk_Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs.yaml` also supplies
direct FP16 C/D at indices 0, 83 and 93. Those entries select B contiguous
along K and use `StreamK: 0` with single-split output.
The 104CU and 110CU gfx90a Aldebaran GridBased catalogs
`aldebaran_Cijk_Alik_Bjlk_BBS_BH_Bias_HAH_SAV.yaml` both select BF16 A/B
and C/D at index 0. They produce the same assembly as
`--emit-config k0 --target gfx90a --prefetch 2 --ab-format bf16 --cd-format bf16`.

Use `--inspect-k0-yaml INPUT` to print a JSON report for every solution in
a catalog. The report counts accepted requests by configuration and data
format and records rejection reasons, including restrictions from the
generator's request validator. Each accepted row gives the original
`SolutionIndex`, its named K0 configuration, operand layout, A/B and C/D formats,
and prefetch value. Inspection reads the input and writes the report to
standard output. Assembly and runtime tests follow during generation and
verification.

The output path is published after generation succeeds. The application
rejects a destination that already exists. The same command is available
with `BUILD_TESTING=OFF`. The test build retains `llvm-k0-yaml-probe` for
stdout captures and checks that it produces the same bytes as the CLI.

A prefetch value of 0 stages each block after computing its
predecessor. A value of 1 issues the next block's reads before the current MFMA.
A value of 2 queues an additional block and carries it across iterations. The
gfx950 backend drains both queued read groups just before LDS publication in
the two-block prototype. The CTest compares each assembled ABI with the
original capture, checks instruction order, and checks assembly and object
repeatability.

### gfx942 catalog with preshuffled A

The native gfx942 HSS GridBased solution at index 0 in
`aquavanjaram_Cijk_Alik_Bljk_HSS_STA_BH_Bias_HA_S_SAV_UserArgs.yaml`
selects the existing `k0-32x16-mfma16-preshuffled-a` request. The
catalog's `SwizzleTensorA: true` declares the storage format. The
caller packs A into `COL16_4R8` and keeps B K-contiguous. The kernel
uses FP16 A and B, FP32 C and D, DepthU64, prefetch 2 and one split.
The source specifies workgroup mapping 6, XCC settings 8 and −1, and
separate C axes. The launch takes the same 176-byte argument layout as the pinned
original version-3 kernel.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$gfx942_hss_preshuffled_catalog"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx942_hss_preshuffled_catalog" \
  --output "$out/gfx942-hss-preshuffled.s" --solution-index 0
```

### Two-plane FP32 workspace from YAML

The optional `--narrow-split-workspace 2` selects the fixed
`MultipleBuffer` workspace contract for native gfx90a K0. It accepts
the 32×32 MFMA16 tile with B contiguous along K, DepthU64 and prefetch
2. It checks the explicit source split count, workgroup and wave
geometry, and the accumulation and scheduling options. The GEMM
writes two FP32 workspace planes. The caller passes those planes to
the matching original conversion kernel to produce FP16 or BF16 D.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$gfx90a_hhs_catalog" --narrow-split-workspace 2
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx90a_hhs_catalog" \
  --output "$out/hhs-split.s" --solution-index 15 --narrow-split-workspace 2
```

CPU replay covers Aldebaran 104CU Equality HHS index 15 and BBS index
21. BBS index 22 selects the same assembly as index 21. The ordinary
invocation still requires one split for narrow C/D.

The same option accepts Aquavanjaram gfx942 HHS row 327 from the
`Alik_Bljk_HHS_BH_Bias_HAS_SAV_UserArgs` catalog. It reuses the
96×128 MFMA16 tile with DepthU64 and checks the row's v3 launch
packet, non-coalesced split, and mapping and stagger settings.

```sh
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx942_hhs_catalog" \
  --output "$out/gfx942-hhs-split.s" --solution-index 327 --narrow-split-workspace 2
```

The original host selects its `PostGSU2` converter family. The gfx942
CPU replay compares both FP32 workspace planes and final FP16 D
with the pinned original for both device LTO modes. It checks all
three widths with FP32 and FP16 bias. [Row 327 verification and commands](bench/results/llvm-coverage-20261219/gfx942-k0-split-row327.md)

### gfx942 mixed FP16 and FP8 FNUZ from YAML

The gfx942 Equality catalogs describe which operand holds one-byte
FP8 FNUZ elements. The other operand, C and D use FP16. The generator
uses the existing shared FP16 matrix instructions and accumulates in
FP32. A is contiguous along M and B along K. The source must describe
the verified 32×16, 128-thread shape with DepthU64, prefetch 2, one split
and Stream-K disabled.

The inspector reports each operand format, the argument count and byte
size, and the launch ABI to pass to emission. The alpha/beta layout uses
26 arguments and 136 bytes (`standalone-v3-136`). The layout with
nullable scalar A/B scale pointers and the scale-vector, bias and
activation fields uses 35 arguments and 192 bytes
(`standalone-v3-192`). Both are version 3.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$gfx942_fp8_catalog"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx942_fp8_catalog" \
  --output "$out/fp8.s" --solution-index 27 --launch-abi standalone-v3-192
```

This command uses the scalar-scale source catalog. Pass
`standalone-v3-136` for the source record with the alpha/beta layout.
The four verified source records use index 27 in the A-FNUZ and B-FNUZ
files for each layout.

The B-FNUZ catalog path also supports the verified 64×16, 256-thread
DepthU128 selections. The unscaled Equality rows use workgroup
mapping 1 and M/N/K element multiples of 8/8/32. The scaled Equality
row uses mapping 16 and 8/1/1. The scaled GridBased rows use mapping 1
or 20 and 1/1/1, with user arguments enabled. The same 136- and 192-byte
version-3 options apply.

### gfx950 Stream-K launch profiles

The standalone generator has two whole-tile Stream-K 5 profiles for FP16 A/B,
FP32 C/D and a 160×32 macro tile. The static profile assigns one tile to
each workgroup. The persistent profile advances by the grid size and
runs the same tile body again. Both use the original 216-byte
version-3 packet. A third profile uses the same packet for a
160×32×128 GEMM with one batch and two workgroups. Each workgroup
computes half of K. The second publishes its FP32 partial to workspace,
and the first combines the partials and applies alpha and beta once.
The dynamic profile takes whole tiles from eight work queues. Each queue
uses one 128-byte counter line and resets its counter after the launch.
The profile accepts positive K, at least eight workgroups and at least as
many tiles as workgroups. Use the original hybrid dynamic packet with
workgroup mapping word `0x2000` and zero initial counters on an
eight-XCD gfx950 device.
A second dynamic profile splits one 160×32×128 tile into two work
items. Both parts store an FP32 partial and update the tile's arrival
counter. The last part combines both sums and applies alpha and beta.
This profile uses two workgroups, two workspace slots and one arrival
counter immediately after the eight queue cache lines.
The split-2 profile extends the same arrival and output path to at
least two tiles. It requires at least two 32-element K blocks per tile
and gives the first part the extra block when the count is odd. It
handles M/N edges, K tails and strided batches. Allocate two FP32 workspace slots and one arrival
counter per tile, and give each nonempty queue a workgroup.
The mixed split-2 profile uses whole tiles at the beginning and
two-way partial tiles at the end, matching the original host's split
override. Allocate the workspace and arrival words for the partial
tiles. Whole tiles take the same output path without using those slots.
The split-3 profile gives each tile three parts. The final arrival
combines all three in ascending part order, using its local accumulator
and reading the other two from FP32 workspace. It requires at least
three K blocks per tile.
The DepthU64 split-3 profile reuses the same launch and ordered fold for
the 64-element K blocks described by gfx950 HSS Origami solution 111.
The DepthU128 split-4 profile uses the same builders with four 20,480-byte
FP32 workspace slots and one arrival counter per tile. It implements the
four-part launch for gfx950 HSS Origami row 162 and requires at least
four logical K blocks. [Row 162 verification and commands](bench/results/llvm-coverage-20261219/gfx950-stream-k-four-parts.md)
YAML selection accepts explicit part counts for the verified source rows.
The 32×32 BBS K/N experiment also has separate all-split and mixed four-part
named profiles. Use the named profiles for this BBS source row.
[Mixed row181 verification and timing commands](bench/results/llvm-coverage-20261219/gfx950-stream-k-bbs-mixed-benchmark.md)

```sh
generator-llvm-ordinary --emit-config k0-160x32-sk5-static --target gfx950 --output static.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-persistent --target gfx950 --output persistent.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-tree-pair --target gfx950 --output tree-pair.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-dynamic --target gfx950 --output dynamic.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-dynamic-pair --target gfx950 --output dynamic-pair.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-split2 --target gfx950 --output split2.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-mixed-split2 --target gfx950 --output mixed-split2.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-split3 --target gfx950 --output split3.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-split3-depth64 --target gfx950 --output split3-depth64.s
generator-llvm-ordinary --emit-config k0-160x32-sk5-split4-depth128 --target gfx950 --output split4-depth128.s
ctest --test-dir <build> -R '^llvm-k0-gfx950-stream-k' --output-on-failure
```

The tests check launch fields and byte-for-byte repeatability. Configure
`TL_ROCJITSU_GFX950_RUNNER` and `TL_ROCJITSU_GFX950_CONFIG` to include
numerical and rejected-packet checks with functional rocJitsu on the CPU.
[Whole-tile verification](bench/results/llvm-coverage-20261219/gfx950-stream-k-whole-tiles.md) · [Two-workgroup reduction verification](bench/results/llvm-coverage-20261219/gfx950-stream-k-tree-pair.md)

### gfx90a MFMA 32×32×8 solution YAML

The 110CU aldebaran Equality HSS and HHS catalogs for `Ailk_Bljk` can
select the FP16 A/B alpha/beta configurations directly. In each catalog
indices 16 and 29 select 64×128 with DepthU 64, and indices 1, 2 and 18
select 128×128 with DepthU 32. The selector checks the catalog's operand
axes, types, geometry and launch schedule, then uses the same request as
`--emit-config`. The inspector reports the 136-byte standalone v3 launch
ABI and 26 argument fields. Each family has its own C/D pointer type.

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$gfx90a_hss_yaml"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx90a_hss_yaml" \
    --output "$out/k0-from-yaml.s" --solution-index 16 --launch-abi standalone-v3-136
```

### gfx942 FP16 DepthU 128 solution YAML

The Aquavanjaram `Alik_Bljk` HHS Equality catalog selects two MFMA16
kernels at DepthU 128. Both use FP16 A/B/C/D, FP32 accumulation and
K-contiguous operands. The 176-byte version 3 launch packet includes
an alpha scale vector, D bias and activation.

| Tile | Wave group | Catalog solution indices |
| --- | --- | --- |
| 64×32 | 2×2 | 13, 24, 38, 74, 125, 135, 164, 180, 220, 221 |
| 32×64 | 1×4 | 23, 51, 186, 200, 211, 248 |

```sh
"$build/generator-llvm-ordinary" --inspect-k0-yaml "$gfx942_hhs_yaml"
"$build/generator-llvm-ordinary" --emit-k0-yaml "$gfx942_hhs_yaml" \
    --output "$out/k0-from-yaml.s" --solution-index 23 --launch-abi standalone-v3-176
```

Both named requests use `k0-TILE-256-mfma16-depth128` with prefetch 2.
Selection checks GlobalSplitU 1 and the replayed source profiles.
The raw CPU runner's `--gfx942-hhs-depth128 ROWS COLUMNS WGM GSU CHECK`
option accepts the packed workgroup-mapping and split/stagger words.
Use `full` for a complete grid, or `prefix` to check which D tiles a
five-workgroup dispatch writes with eight XCC stripes.

### K1 grouped solution YAML

The standalone generator reads gfx942 grouped catalog records with FP16 A/B,
FP32 accumulation and FP32 or FP16 C/D. The accepted rows use K-contiguous
A, N-contiguous B, grouped user arguments, DepthU 32, wave64 MFMA16,
prefetch 2, local and global split 1, and StreamK 0. The reader checks their
ISA and geometry against the named 16×16, 32×16 or 32×32 K1 request.

```sh
"$build/generator-llvm-ordinary" --inspect-k1-yaml "$gfx942_grouped_yaml"
"$build/generator-llvm-ordinary" --emit-k1-yaml "$gfx942_grouped_yaml" \
    --output "$out/k1-from-yaml.s" --launch-abi standalone-v3 --solution-index 2
```

In the Aquavanjaram HSS and HHS FreeSize catalogs for `Alik_Bjlk` grouped
user arguments, indices 0, 2 and 6 select 16×16, 32×16 and 32×32,
respectively. Generated metadata uses the standalone v3 K1 launch layout
with a 144-byte argument segment. Pack launch arguments with that schema.
The inspector identifies `standalone-v3` and reports accepted configurations
and rejection reasons. The emission command rejects a missing schema or
a different packet version before publishing a file.

On gfx90a, index 2 in the 110CU `Alik_Bljk` full-epilogue GridBased
catalog selects 32×32 MFMA16 with K-contiguous operands. The HSS catalog
uses `k1-32x32-mfma16 --operand-layout b-k` with FP32 C/D. The HHS catalog uses
`k1-32x32-mfma16-hhs` with FP16 C/D. Both use a 144-byte standalone v3
launch packet with the same record offsets. The HHS launch metadata
describes the existing C and D pointers as FP16.

```sh
"$build/generator-llvm-ordinary" --emit-k1-yaml "$gfx90a_hhs_grouped_yaml" \
    --output "$out/k1-hhs.s" --solution-index 2 --launch-abi standalone-v3
```

The gfx90a 110CU GridBased HHS row 2 for `Ailk_Bjlk` and `Ailk_Bljk`
uses the same typed launch packet with A contiguous along M. The named
HHS request uses `--operand-layout a-free` for B contiguous along N or
`--operand-layout a-free-b-k` for B contiguous along K. Both use DepthU32
and scalar output stores.
[A-free HHS verification](bench/results/llvm-coverage-20261219/gfx90a-k1-a-free-hhs.md)

The raw CPU runner's `--gfx90a-k1-hhs-workspace` check exercises packed
and external records. It checks all argument-record bytes and both
guard regions while replaying complete and partial workgroup grids.

### K0 and K1 on gfx90a

Build `generator-llvm-ordinary` with `TL_ENABLE_LLVM_ORDINARY=ON` and
`TL_ENABLE_LLVM_LDS_PILOT=ON`. The target option reuses the K0 builders and
preserves the 176-byte host argument layout. LLVM emits the gfx90a kernel
descriptor with ten preloaded dwords.

```sh
"$build/generator-llvm-ordinary" --emit-config k0 --target gfx90a --output "$out/k0-gfx90a.s"
"$amd_llvm_tools_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj \
    "$out/k0-gfx90a.s" -o "$out/k0-gfx90a.o"
"$amd_llvm_tools_bin/ld.lld" -shared --no-undefined "$out/k0-gfx90a.o" -o "$out/k0-gfx90a.hsaco"
```

Use `--emit-k0-yaml "$k0_solution_yaml" --target gfx90a --output PATH`
to keep the saved K0 prefetch setting. The CTests named `llvm-k0-gfx90a-kernel`
and `llvm-k0-gfx90a-linked-replay` check all three settings. For grouped K1,
use `--emit-config k1 --target gfx90a`. The corresponding K1 checks verify
the 144-byte host argument layout and replay packed and external grouped
records. CPU replay exercises the optimized IR from both the device LTO and
per-module builds.

The GPU runner builds K0 ahead-of-time variants and checks them against the
installed hipBLASLt solution and a CPU reference before recording paired timings.
The K1 runner uses the installed hipBLASLt grouped API for its GPU comparison.
[gfx90a testing commands](bench/README.md)

### Verify wait-pass substitution on gfx90a

On Linux, add `-DTL_VERIFY_LLVM_WAIT_PASS_ADAPTER=ON` to the pinned ROCm 7.2.4
LLVM 22 static SDK configuration. Use a separate build directory for each
`TL_ENABLE_LLVM_LTO` setting. The CTest links a second copy of the normal
generator entry point and uses the host linker's `--wrap` option to replace
the AMDGPU wait-pass factory. The adapter runs on LLVM's machine function
after register allocation. CTest exercises the replacement wait pass for
K1 and for K0 builds with wide staging enabled. Scalar-only K0 builds
exercise delegation to the stock wait pass.

```sh
cmake --build "$build" --target generator-llvm-ordinary generator-llvm-wait-pass-through
ctest --test-dir "$build" --no-tests=error --output-on-failure -R '^llvm-k[01]-wait-pass-through$'
```

For prefetch 0, 1 and 2, the test requires exactly one invocation of the
adapter on K0, compares complete assembly and ELF bytes against the stock
LLVM generator, and checks repeatability. The ABI check reads the assembled
descriptor and compares the argument records with the original reference.
It requires a 176-byte argument segment, wave64, and ten words preloaded
at offset zero. The link hook depends on a private LLVM factory in the
pinned static SDK. It is scoped to the opt-in test executable.

### Compare StinkyTofu wait queues with LLVM

For the opt-in wait-pass test above, also enable `TL_ENABLE_LLVM_K0_WIDE_STAGING`
and set `TL_STINKYTOFU_WAIT_CHECKER` to a path to
`shared/stinkytofu/tools/waitcnt-check/waitcnt_check.py`. This audit uses the
checker from ROCm Libraries commit
`e5f73a02845b4d3458fb4cf7c590de2e0357948c`. Use `ctest -V` to see the
comparison. Enable both `TL_LLVM_K0_EARLY_LDS_PUBLISH` and
`TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS` in a separate build to compare the
alternating schedule.

The adapter reads control-flow edges and physical register units from LLVM's
`MachineFunction`. For whole-kernel VMEM analysis it merges possible load
destinations at each wait-counter depth. That bounds the state even when
many paths flow into the same block. It retains separate incoming queues
for LGKM, where scalar loads can complete out of order. VMEM stores count
toward outstanding VMEM operations.
The adapter materializes needed wait markers and removes redundant
markers before continuing code generation. It skips LLVM's stock wait
pass. Native mode rejects bundles, unmodeled memory and side effects,
and soft waits with partial counters before planning. Emission takes
one generator invocation and needs no Python, trace, or plan file.

CTest compares packed waits and their instruction positions for the full
kernel, then compares complete assembly and ELF bytes with stock LLVM
and checks the host launch ABI. When configured with StinkyTofu's Python
checker, it also compares the checker’s wide-loop plan with the adapter’s. For LGKM,
the test compares each native wait site and count with the waits stock
LLVM adds, including which barrier markers become real waits. A machine
instruction fixture checks that a scalar consumer still needs
`lgkmcnt(0)` after `lgkmcnt(1)` with two scalar loads outstanding.
Another fixture requires `vmcnt(1)` when a store follows the load whose
result the next instruction consumes. Rejection tests check the diagnostic
for a bundle, unsupported memory and side-effecting instructions, and
partial soft waits on either counter. The analysis keeps all CFG edges
and does not apply StinkyTofu's C++
branch-fact pruning.

On gfx90a LDS and scalar memory share `lgkmcnt`. The adapter can wait for
a specific result by queue depth on an LDS-only path. It picks the newest
producer when an instruction consumes multiple outstanding results.
A scalar-memory operation in the queue forces a full drain because a
partial wait cannot identify which scalar result has returned.
[LLVM wait-count handling](https://github.com/llvm/llvm-project/blob/llvmorg-22.1.0/llvm/lib/Target/AMDGPU/SIInsertWaitcnts.cpp)

| Wide K0 schedule | VMEM wait sites in wide blocks | Waits before the two steady-loop LDS stores |
| --- | ---: | --- |
| Standard | 6 | `vmcnt(1)` then `vmcnt(0)` |
| Alternating | 9 | `vmcnt(3)` then `vmcnt(2)` |

The whole-function LGKM check matched 20 newly inserted waits with LTO on
and 21 with LTO off for prefetch 0, 1, and the standard prefetch-2 build.
The alternating prefetch-2 build matched 26 and 27, respectively.
In every build the adapter also materialized two `lgkmcnt(0)` barrier
waits. At each pre-barrier marker it checks for outstanding operations
on any incoming path. The adapter turns the marker into a real wait
when needed and leaves the workgroup barrier instruction in place.

The test disables a stock wait in a captured trace to verify the checker
detects the exposed dependency. It also tightens one planned wait per
counter and requires exactly that instruction to change in the assembly.

From the codegen directory, run the adapter-only wait pass with a fresh
output directory and the same K0 request for the two executables.
The CTest covers `PrefetchGlobalRead` values 0, 1, and 2.

```sh
TL_K0_NATIVE_WAIT_PASS=1 "$build/generator-llvm-wait-pass-through" \
  --emit-k0-yaml "$k0_solution_yaml" --target gfx90a --output "$out/k0-stinky.s"
"$build/generator-llvm-ordinary" \
  --emit-k0-yaml "$k0_solution_yaml" --target gfx90a --output "$out/k0-stock.s"
cmp "$out/k0-stinky.s" "$out/k0-stock.s"
```

To compare individual parts with LLVM still running its wait pass, use
`TL_K0_STINKY_WAITS=1` for wide-path VMEM or `TL_K0_STINKY_LGKM=1`
for whole-kernel LGKM.

For K1, use the same adapter switch and the existing `--emit-config k1`
request.

```sh
TL_K0_NATIVE_WAIT_PASS=1 "$build/generator-llvm-wait-pass-through" \
  --emit-config k1 --target gfx90a --output "$out/k1-adapter.s"
"$build/generator-llvm-ordinary" \
  --emit-config k1 --target gfx90a --output "$out/k1-stock.s"
cmp "$out/k1-adapter.s" "$out/k1-stock.s"
```

K1 matched all 20 stock waits with LTO on and off and preserved the
144-byte argument segment, wave64, and ten preloaded argument words.
The CPU checks compared the entire assembly, assembled ELF, and linked
HSACO byte for byte.

Add `TL_K0_WAIT_AUDIT="$out/k0-wait-trace.json"` to the K0 adapter
command above to save diagnostic data for
`k0_wait_queue_audit.py --trace … --checker …`.

### Run adapter-generated K1 on gfx90a

Use the [pinned toolchain and GPU environment](bench/README.md#match-the-build-environment-on-gfx90a).
Start with the CTest command above. From the codegen directory, run the
following in Bash with `build` set to the adapter build directory. The
CPU step assembles and links both kernels and checks their launch ABI.
The GPU step checks packed and external grouped launches against CPU GEMM
and installed hipBLASLt for the same inputs.

```bash
(
  set -euo pipefail
  rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
  out=$(mktemp -d)
  args=(--rocm "$rocm" --llvm-bin "$rocm/lib/llvm/bin" --compiler /usr/bin/clang++-20)
  runner=(python3 -B bench/gfx90a-k1.py)
  stock="$build/generator-llvm-ordinary"
  adapter="$build/generator-llvm-wait-pass-through"

  "${runner[@]}" "${args[@]}" --generator "$stock" --output "$out/stock" --build-only
  TL_K0_NATIVE_WAIT_PASS=1 "${runner[@]}" "${args[@]}" --generator "$adapter" \
    --output "$out/adapter" --build-only
  for ext in s o hsaco; do
    cmp "$out/stock/k1.$ext" "$out/adapter/k1.$ext"
  done

  export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  TL_K0_NATIVE_WAIT_PASS=1 "${runner[@]}" "${args[@]}" --generator "$adapter" \
    --output "$out/gpu" --device "${HIP_DEVICE:-0}" --rounds 0
  printf 'Results in %s\n' "$out"
)
```

Save `gpu/verification.json` and `gpu/k1.check.tsv` from the printed
directory. With matching HSACO bytes, the stock and adapter both send
the same code to the GPU. To measure the effect of the wait-pass
replacement itself, compare CPU generation time using the same request
and build flags. GPU timing becomes relevant when a wait or schedule
experiment changes the emitted kernel.

### K0 wide operand staging

Add `-DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON` to the CMake invocation to try the
64-bit staging path for K0. Set `-DTL_LLVM_K0_WIDE_OPERAND=a` or `b` to widen
one operand and keep the other scalar. The default `both` applies the path to
both matrices. After resolving each batch address, the workgroup checks for a
complete output tile, K divisible by 32, and an eight-byte-aligned base and
leading stride divisible by four FP16 elements for each widened operand.
Each wide read moves four adjacent values into the padded LDS layout.
Other tiles and launches use the guarded scalar staging loop.

The assembly checks verify the widths of the global reads and LDS writes, their
order relative to MFMA, and the cross-wave barriers. With device LTO enabled,
the CPU replay also counts executions of the wide loads and checks both paths
against the scalar GEMM and split-K workspace oracles. The option defaults off.

### Full device LTO

Add these settings to the ROCm SDK configuration above.

```sh
-DTL_ENABLE_LLVM_LTO=ON -DTL_LLVM_DEVICE_CLANG="$amd_llvm_tools_bin/clang++"
```

The build uses ROCm Clang to compile the tile-count helper for each enabled
target and embeds the bitcode in the standalone executable. At generation time, the
C++ builders produce the selected kernel's IR and LLVM's full LTO library
inlines the helper before AMDGPU emits assembly. All three configurations use the
same helper and the public `kernel::generate` request type.

The linked replay test reads the optimized IR from that generator and
compares all three K0 prefetch settings with the scalar GEMM and split
workspace oracles. It exercises grouped records, strided and pointer-array
batches, partial K blocks and a two-byte-aligned global A pointer. The YAML
test generates with an empty executable search path and compares the
assembled launch contract with the original.

`llvm-k1-linked-replay` exercises the optimized K1 function with packed and
external grouped launches, later records, partial tiles, strided batches,
alpha-zero inline output, and split-K workspace writes. It checks the results
against the same independent CPU oracles. `llvm-ordinary-kernel` compares K1's
assembled metadata and descriptor with `tests/fixtures/k1/kernel.s` and
compares the generated assembly and object bytes across runs.

```sh
cmake --build "$build"
ctest --test-dir "$build" --no-tests=error --output-on-failure
```

## gfx1100 WMMA GEMM

The gfx1100 writer adapter uses the pinned TensileLite writer and its rocisa register pools.
The C++ register policy reads the writer's LDS and register capabilities and supplies the
occupancy and VGPR budget before the writer allocates store registers. The adapter records
those inputs, pool limits and final register counts in its optional receipt.

```sh
"$writer_python" -B "$build/gfx1100_writer.py" \
  --source "$writer_source" --logic "$logic" --solution-index 0 \
  --register-policy "$build/libgemm-register-policy.so" \
  --output "$out/gfx1100.s" --receipt "$out/gfx1100-registers.json"
"$amd_llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1100 -filetype=obj \
  "$out/gfx1100.s" -o "$out/gfx1100.o"
ctest --test-dir "$build" -R '^gemm-register-budget-test$' --no-tests=error --output-on-failure
```

Use a writer checkout and CPU environment with the matching rocisa package. The pinned
gfx1100 input and exact-byte replay are in the S5 gfx1100 evidence directory in Sand.
Use the AMD LLVM tools from that writer's ROCm 7.2.4 profile for its gfx1100 assembly.

## Argument and epilogue audits

Run the direct argument tests and the K0 coverage audit with the same CPU build.

```sh
ctest --test-dir "$build" -R '^argument-route-audit-(test|probe)$' --no-tests=error --output-on-failure
```

The unit cases check offsets, bindings, selection and load operands with values in the test source. The integration test checks each matrix anchor, compares the complete mapped argument regions, and assembles the generated K0 kernel for gfx950. The matrix records host reachability separately from the assembly check. K0's host can select ArgTypes 0 and 3. The ArgType 1 and 2 cases exercise branches present in K0 using synthetic inputs. The 196-byte grouped host record needs its own grouped reference. [Coverage matrix](tests/fixtures/k0-argument-route-coverage.json)

The same matrix also drives the batch and split, epilogue, edge and tail, and combined feature audits. Run their direct tests and assembly checks with:

```sh
ctest --test-dir "$build" -R '^(batch-split|epilogue|edge-tail|combined-feature)-audit-(test|probe)$' \
    --no-tests=error --output-on-failure
```

The LLVM runner reads the same complete K0 assembly from `generator --emit-k0-stdout`. The generator reports failure with a nonzero status.

The developer probes use `--emit-compute-probe OUTPUT` and `--emit-batched-compute-probe OUTPUT`.
