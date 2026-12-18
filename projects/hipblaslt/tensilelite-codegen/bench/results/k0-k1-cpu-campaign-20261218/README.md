# K0 and K1 CPU validation and GPU handoff

**The K0 and K1 sweeps passed CPU emulation on all three targets.** Each image assembled, preserved the launch ABI and repeated
its assembly, object and linked bytes. The instruction counts below help
select candidates for hardware testing.

| Target | K0 settings with CPU proof | K1 settings with CPU proof |
| --- | ---: | ---: |
| gfx90a | 396 | 4 |
| gfx950 | 1,326 | 4 |
| gfx1250 | 432 | 196 |

The GPU runbook has 59 images in eight comparison groups. All packages
were rebuilt twice from clean build directories using its commands. Both
builds matched the CPU-tested assembly, object and code-object hashes.
The runbook runs correctness before timing and records a repeat of the same image
to show timing variation. [Exact GPU commands](GPU.md) · [CPU proof per shortlisted image](GPU-VERIFICATION.tsv)
[Hardware campaign results](../k0-k1-gpu-shortlists-20261218/README.md)

The CPU sweeps passed **2,614,318 extended launch checks**. An
independent reassembly and link reproduced all **2,266 distinct code
objects** and verified their launch ABI. The validator rejected every
deliberate eight-byte change to the K0 or K1 argument size.
[Reassembly and ABI results](cpu-relink-summary.tsv)

The public AOT API matched serial assembly byte for byte on 27,648
concurrent requests. Each LTO mode used six fresh processes with six
threads and 12 requests spanning K0, K1 and the three targets. The test
caught a one-byte change to the expected assembly in both modes.
[Concurrent generation results](cpu-concurrent-generation.tsv)

Fresh release builds passed all 112 CTest checks three times with device
LTO on and three times with it off. The 11 Python benchmark checks also
passed.

## Why the GPU recipe pins the host compiler

The MI210 campaign saw different code-object hashes with a GCC 13 build.
We reproduced the mismatch with GCC 14.2 for gfx90a wide K0 at prefetch 1
and grouped K1 at O2, both with device LTO off. Their launch ABIs still
matched. The GCC K0 image passed 780 partial-grid checks and five
prefetch fixtures in rocJitsu. The GCC K1 image passed eight packed and
external launches.

The shared grouped-record guard checks that the record pointer exists
and the record count is nonzero. TensileLite builds both comparisons
inside the argument list of `CreateAnd`. Clang and GCC insert those
comparisons in opposite orders, as seen in the IR before optimization.
Both host builds produced identical assembly when fed the same captured
IR. Explicitly sequencing the affected IR calls in scratch GCC 14.2
builds reproduced the assembly, object and code-object bytes for all
59 shortlist images across the three targets.
[Grouped-record guard](../../../llvm-k0-routing.cpp#L106)
[Use the pinned compiler and verify the image hashes](GPU.md#cpu-build-setup)

A separate build using AMD Clang 22 as the host compiler reproduced all
59 published images, including their assembly and unlinked object bytes.

## Grouped K1 on gfx90a and gfx950

**First GPU comparison** · Time four compiler settings on each device using
the same grouped launch contract. All eight images have distinct code-object
hashes. Each passed both packed and external launches on four CPU-checked
fixtures in rocJitsu. The images are ready for device correctness checks.
[Image hashes and CPU check counts](k1-cdna-cpu.tsv)

| Fixture | Records | What it exercises |
| --- | ---: | --- |
| Default | 3 | Mixed dimensions, leading dimensions and beta |
| Aligned | 3 | Aligned operand addresses and an even reduction |
| Skewed | 9 | Uneven workgroup counts, edge tiles, batches and active beta |
| Late records | 129 | Work in records 5, 64 and 128 with inactive intervening records |

The checks used the real HIP 7.2.4 launch API under rocJitsu at
`e87e18890e8f55caf444e6d7051c2a9e33c67b49` with the MI210 and MI350X KMD
configurations. Each check compared D against CPU GEMM, including
padding. The build checked the 144-byte K1 launch contract and reproduced
assembly, object and linked bytes on each run. The source revision was
`97d5ae9811c593ddc53ffe2c5ce3647dd90f25e2`, with ROCm 7.2.4 LLVM 22 and host
Clang 20. These results describe functional emulation. [Device correctness and timing commands](GPU.md)

### Replay both CDNA routes directly from the code objects

The same eight images also passed raw rocJitsu dispatch with matrix and
grouped record addresses above 4 GiB. Across 64 launches, the packed and
external routes matched 409,856 CPU GEMM values and preserved 354,960
padding slots. Each launch used the simulator's buffer bounds check and
produced a race detector report with zero detected races. The four
fixtures exercise mixed bias and activation as well as default, aligned,
nine-record and 129-record routing. This uses the K1 descriptor's 256-thread
workgroup and the same launch packet as the HIP benchmark.
[Per-image results](k1-cdna-raw.tsv)

Use the raw replay executable built with
[the pinned rocJitsu instructions](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu).
Set `target=gfx90a` and `board=mi210`, or `target=gfx950` and
`board=mi350x`. Set `k1_dir` to one compiled profile directory.

```bash
config=$(mktemp /tmp/rocjitsu-k1-cdna.XXXXXX.json)
python3 - "$rocjitsu_src/configs/${target}_${board}_kmd.json" "$target" > "$config" <<'PYTHON'
import json
import sys
from pathlib import Path

config = json.loads(Path(sys.argv[1]).read_text())
config["vm"]["target"] = sys.argv[2]
config.update(wait_checking="on", require_all_plugins=True,
              plugins={"race": {}}, sinks={"types": ["stdout"]})
print(json.dumps(config))
PYTHON
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$k1_dir/k1.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$config" "$k1_dir/k1.hsaco" "$symbol" --k1-cdna "$target"
```

### Compare with the public hipBLASLt catalog in emulation

ROCm 7.2.4 hipBLASLt 1.2.2, revision `dabb6df2b9`, matched CPU GEMM and
the LLVM K0 image for all four tested fixtures on MI210 and MI350X models.
These cover one tile, multiple tiles, pointer-array batches and active beta.

The same package selected grouped algorithm `104710` on gfx90a and
`478706` on gfx950. The benchmark now uses the package's device user
argument API to launch that reference. The previous host-argument
initialization returned `HIPBLAS_STATUS_INTERNAL_ERROR`. All four LLVM compiler configurations and both K1 routes matched the
public grouped result for the default and aligned fixtures on both targets.
The nine-record fixture also matched on gfx90a. The public gfx950 catalog
returned no grouped solution for the nine-record fixture. An independent
enumeration evaluated 13,654 candidates and found none supported within
the 128 MiB workspace budget.

The 129-record verification runs terminated with SIGSEGV on both emulated
CDNA targets with the public comparator enabled. The same eight generated
images completed both 129-record launch routes under the same runtime
with the CPU oracle. The device commands keep grouped hipBLASLt
comparison separate from the CPU-oracle check. The public 7.2.4 package
has no gfx1250 device catalog.
[All grouped CDNA fixture results](k1-cdna-public-shortlist.tsv)

[Reference results and algorithm indices](public-reference.tsv)

## K0 prefetch correctness fixtures

Before timing, `gfx90a.py verify --prefetch-fixtures` can exercise the
schedule with compact inputs. The seven full K blocks reach steady state
at both prefetch depths. Adding one K element exercises the drain and the
tail with aligned inputs. The two shifted cases change one operand at a
time. The odd-stride case also checks edge tiles, two batches, active beta
and untouched D padding.

On gfx950, all 96 ordinary K0 images passed 14 CPU-emulated launch checks
each. The 1,344 checks cover four operand-staging choices, prefetch 0–2,
padded and compact LDS, and O1/O2 with device LTO on and off. The launch
checks cover ordinary tiles, distinct pointer-array batches, split-K
workspace planes and the direct epilogue. The five prefetch checks exercise
the steady loop and fallback paths independently. All 96 images have distinct
code-object hashes and preserve the 176-byte launch contract.
[Images, register counts and check totals](k0-gfx950-core.tsv)

The five fixtures are separate from the 15 standard timing workloads. The
raw rocJitsu runner also accepts a gfx950 tail-grid geometry, for example
`--gfx950-tail-grid 256 64 64`. It uses that image's workgroup grid to
check every K from 0 through 257 at aligned, padded and shifted addresses
above 4 GiB. Both the existing 32×64 control and the 64×64 direct-to-LDS
image passed all 3,870 cases and preserved output padding.

## Keep actual schedules in the gfx90a comparison

Use `--keep-observed-schedules` with the early and alternating publication
build to keep the actual LLVM outputs in the manifest. In the O1, device
LTO-off comparison, both compact-LDS variants lost their requested partial
prologue wait. Their linked images still passed the five prefetch
fixtures, and all six images reproduced their assembly, object and HSACO
bytes across builds with and without the flag. The manifest identifies
which schedules matched the request and why the observed ones differed.

`select-gpu-profiles.py` copies the selected images into a directory with
its own manifest and checks every transferred hash. The command works with both K0 and K1 manifests.

The full gfx90a sweep has 360 staging, compiler, scheduler, publication
and LDS settings, plus 36 direct-LDS comparison settings. These produce
384 distinct images. All 396 passed the nine main checks and the five
prefetch checks. For 32 requested publication schedules, LLVM emitted a
different legal schedule. It dropped a partial prologue wait in 28 cases
and a partial wait after younger reads in four cases. These 32 independently
rebuilt images passed the same CPU GEMM checks. The task compares the
actual emitted schedules on the device.
[Per-setting assembly, object and image hashes](k0-gfx90a-cpu.tsv)

All 20 shortlisted gfx90a images matched the installed hipBLASLt catalog
and CPU GEMM on the MI210 model for all 15 standard workloads and five
prefetch cases, including 4096³. The 400 comparisons include the six
O1 schedule images and four 32-bit LDS copy images. The ten gfx950
images passed the same comparison contract.
[Installed solution for each comparison](k0-gfx90a-public-shortlist.tsv)

## gfx90a K0 modeled instruction counts

**Time wide staging on both aligned and tail workloads, and compare direct
LDS with the register-staged control.** The wide-tail arm retained wide
loads on the complete K blocks with aligned input. Direct LDS changed
the number of waits and barriers in the aligned loop.

| O2, device LTO off, prefetch 1 | Aligned global-memory instructions | K-tail global-memory instructions | Aligned waits | Aligned barriers |
| --- | ---: | ---: | ---: | ---: |
| Scalar | 1,056 | 1,124 | 1,136 | 224 |
| Wide A and B | 384 | 1,124 | 1,376 | 224 |
| Wide A and B with a separate K tail | 384 | 416 | 1,328 | 224 |
| Register-staged 32-bit LDS copy | 608 | 1,124 | 1,440 | 224 |
| Direct 32-bit LDS copy | 608 | 1,124 | 688 | 128 |

The aligned and tail fixtures are 64×64 with K of 224 and 225. The
wide-tail arm used 1,124 global-memory instructions when B was shifted.
The CPU model also executed all six O1 schedule images, including the
two LLVM outputs that dropped the requested partial prologue wait. All
100 model dispatches matched CPU GEMM and preserved D padding.
[Instruction counts for every candidate and fixture](k0-gfx90a-model.tsv)

To repeat the trace, pass `--gfx90a-instruction-profile` and a prefetch
fixture name to the raw replay runner. Use the MI210 configuration with
the instruction-mix plugin. The existing Python `profile_dispatch`
helper accepts `lds_banks=False` because the bank model supports gfx950
and gfx1250. The table reports executed instructions and leaves timing
to the GPU comparison.

## gfx950 K0 geometry and LDS layout sweep

All 1,326 settings passed CPU replay and the five prefetch checks, yielding
1,246 distinct code objects and 6,630 prefetch checks. The geometry
sweep includes MFMA16 and MFMA32, separate tails, B transpose, LDS
padding and permutation, and direct and interleaved LDS copies.
[Per-setting ABI, hashes and CPU checks](k0-gfx950-cpu.tsv)

The ten shortlisted images matched public hipBLASLt and CPU GEMM on the
full 15-workload suite, including 4096³, and the five prefetch fixtures
under the MI350X emulated HIP launch path. Separate race detection
reported zero races across the ten images on aligned, K-tail and N-edge
model dispatches. [Installed solution for each comparison](k0-gfx950-public-shortlist.tsv)

The extended K-tail grid covered 89 distinct images, including the
32×64 layout changes and the larger LDS copy modes. Each image checked
3,870 launches, varying K from 0 through 257, operand alignment and
stride, and full or edge tiles. All 344,430 launches matched the CPU
result and preserved output padding with operands above 4 GiB.
[Extended gfx950 tail-grid results](k0-gfx950-tail-grid.tsv)

## K0 memory checks on gfx90a and gfx950

The combined buffer-bounds and race replay covered all 384 distinct
gfx90a K0 images and all 1,246 gfx950 K0 images. Every gfx90a image passed
the five prefetch cases. Every gfx950 image passed aligned, K-tail and
N-edge cases using its own workgroup geometry. All 5,658 dispatches
matched CPU GEMM, preserved output padding, accessed buffers within the
uploaded ranges and reported zero detected races.
[Checks per code-object hash](k0-cdna-memory.tsv)

### Partial grids on the CDNA shortlists

All 20 shortlisted gfx90a K0 images and all ten gfx950 images passed the
partial-grid check. Each ran 780 cases with matrix addresses above 4 GiB.
The check compares the executed tiles with CPU GEMM and checks that
unlaunched tiles retain their original contents while the workgroup
prefix, signed block order and XCC stripe change.
[23,400 dispatches across 30 images](k0-cdna-mapping.tsv)

Use the raw replay runner with `--gfx90a-mapping-grid` on the MI210
model, or `--gfx950-mapping-grid THREADS TILE_ROWS TILE_COLUMNS` on the
MI350X model. Enable `TL_ROCJITSU_CHECK_BUFFERS=1` to check each global
or scalar memory access against the uploaded ranges.

## gfx950 split-K conversion

All 96 ordinary K0 images also passed a second dispatch with the captured
gfx950 conversion kernel. For each image, four cases checked both
workspace planes, their guard values, and final D including padding. The
cases cover interleaved and coalesced workspace with a populated or empty
second split. The result matched CPU GEMM and the public hipBLASLt
reference. [384 conversion checks](k0-gfx950-split-conversion.tsv)

Use `gfx90a.py verify --split-workspace --conversion-image "$converter"`
with the gfx950 manifest. The pinned converter is the gfx950
`Kernels.so-000-gfx950.hsaco` captured by the original writer. Its SHA-256
is `0306f05da4c1dfb650c1d21bf5ad256ebc5ec6302f8cf4147843acabec559ca9`.
The benchmark checks the converter's target, exported symbol and
128-byte launch layout before dispatch. The conversion image from the
public 7.2.4 package has a different layout and was rejected.

## gfx950 modeled instruction counts

**Time the 64×64 and larger direct-to-LDS tiles on both aligned and edge
inputs.** The 128×128 tile used fewer modeled wave instructions than the
64×64 direct-LDS image on the aligned problem, while the 64×64 padded
control used the fewest on the N-edge problem among these four images.

| O2, device LTO off, prefetch 1 | Aligned wave instructions | K-tail wave instructions | N-edge wave instructions | VGPRs | LDS |
| --- | ---: | ---: | ---: | ---: | ---: |
| 64×64 padded, transposed B | 142,208 | 240,992 | 28,878 | 128 | 24.75 KiB |
| 64×64 direct LDS, transposed B | 112,960 | 231,200 | 37,502 | 120 | 16 KiB |
| 128×128 direct LDS, transposed B | 83,008 | 135,376 | 42,798 | 122 | 32 KiB |
| 256×128 direct LDS, transposed B | 70,688 | 106,600 | 52,347 | 184 | 56 KiB |

The aligned and tail fixtures are 256×256 with K of 224 or 225. The N edge
fixture is 64×129×224. All counts come from verified rocJitsu execution.
The 64×64 PGR2 separate-tail variant reduced modeled instructions from
251,232 to 173,712 on the K tail. It increased modeled instructions on
the aligned and N-edge cases. GPU event timing will show the runtime
trade-off. [All 324 modeled dispatches across 108 images](k0-gfx950-geometry-model.tsv)

## gfx1250 grouped K1 staging and tile choice

All 196 gfx1250 K1 images assembled, repeated byte for byte and passed
the 144-byte launch ABI check. The set covers six staging modes, four
tile shapes and prefetch 1 and 2, plus the scalar 16×16 prefetch-0
control, at O1/O2 with device LTO on and off. The packed and external
routes each passed aligned, skewed and 129-record fixtures with mixed
epilogues. Across the matrix, rocJitsu matched 9,690,632 output values to
CPU GEMM and preserved 8,475,040 padding slots.
[Per-image ABI, hashes and verification counts](k1-gfx1250-cpu.tsv)

**Time both scalar and transposing B loads on the 32×32 tile.** The
32×32 scalar image executed fewer modeled wave instructions on the skewed
nine-record workload, while the transposing image used fewer VGPRs
and issued fewer global-memory instructions. Keep the 16×16
transposing control for the aligned case.

| Packed route, O2, device LTO off, prefetch 1 | Three aligned records | Nine skewed records | 129 sparse records | VGPRs |
| --- | ---: | ---: | ---: | ---: |
| 16×16, scalar | 16,996 | 256,565 | 22,912 | 85 |
| 16×16, global transpose B | 5,800 | 277,129 | 18,177 | 68 |
| 32×32, scalar | 15,757 | 149,972 | 15,702 | 167 |
| 32×32, global transpose B | 12,152 | 165,054 | 14,283 | 156 |

Each cell is a wave-instruction count from a rocJitsu dispatch that matched
CPU GEMM and preserved D padding. On the skewed workload, the two
32×32 images issued 540 WMMA instructions each. The scalar image issued
7,143 global-memory instructions and the transposing image issued 7,013.
The counts help choose GPU comparisons. [96 verified profiles across both routes](k1-gfx1250-model.tsv)

## gfx1250 K0 replay

All 432 settings generated distinct code objects matching the 176-byte
launch ABI. They cross six operand-staging modes, O1/O2, device LTO, masked
A and supported prefetch depths and tile shapes. The 144 32×32 images
matched CPU results in 31 checks each, including distinct batch pointers,
split workspace guards and six output activations with both bias
precisions. The 288 larger-tile images each passed eight checks covering
tile boundaries, K tails, odd strides and pointer-array batches. The
32×32 tests also detected three intentional errors in the launch packet.
[Per-image build and CPU results](k0-gfx1250-cpu.tsv)

### gfx1250 split-K conversion

Every one of the 432 K0 images also passed four split workspace cases
followed by the original gfx1250 writer's conversion kernel. The cases
cover interleaved and coalesced workspace, a split with no K blocks, and
an aligned multi-tile launch. The 1,728 pairs of dispatches matched both
workspace planes and final D against the CPU reference, including guards
and padding. For each image, a fifth test passed a one-float workspace
offset error and checked that the oracle detected it.
[Split and conversion checks per image](k0-gfx1250-split-conversion.tsv)

The converter is `Kernels.so-000-gfx1250.hsaco` with SHA-256
`00d5bdf30791a912984da48aca0c9131cb4e51f93ceea257cddfe247baa136a7`.
Pass it to the raw rocJitsu replay runner as
`--gfx1250-fragment-split "$tile" "$converter"`.

### gfx1250 prefetch and partial grids

The extended K0 checks matched 618,624 emulated dispatches against CPU
GEMM. The partial-grid cases additionally checked that tiles outside the
launched prefix retained their contents.

| Check | Images | Launches | What it covers |
| --- | ---: | ---: | --- |
| Partial-grid mapping | 432 | 336,960 | Signed block order and XCC stripes across all K0 images |
| Prefetch and drain | 144 | 95,040 | K-block boundaries, odd strides and shifted operands on each 32×32 image |
| Fractional input and tile boundaries | 16 | 186,624 | Seeded FP16 values around tile edges, including K up to 513 and addresses above 4 GiB |

[Checks per image and fixture](k0-gfx1250-extended.tsv)

## gfx1250 K0 modeled instruction counts

**Time 64×64 global transpose, masked A and LDS transpose.** The aligned
problem favors the global transpose image by modeled instruction count
among these profiles. Masked A used fewer registers and executed fewer
instructions on the M edge. The LDS transpose variant issued fewer global
memory instructions at the cost of shared memory traffic. Keep a 32×32
control to measure what the larger tile costs in occupancy.

| O2, device LTO off | 256×256×224 | 128×64×225 | 129×64×224 | VGPRs | LDS |
| --- | ---: | ---: | ---: | ---: | ---: |
| 32×32 scalar, PGR0 | 858,112 | 116,320 | 132,196 | 70 | 0 |
| 32×32 global transpose, PGR1 | 285,696 | 91,616 | 53,416 | 70 | 0 |
| 64×64 global transpose, PGR2 | 149,824 | 46,768 | 34,074 | 189 | 0 |
| 64×64 global transpose and masked A, PGR1 | 150,080 | 45,920 | 31,910 | 157 | 0 |
| 64×64 LDS transpose, PGR1 | 152,064 | 45,584 | 33,842 | 159 | 4 KiB |

The three workload columns count executed wave instructions from rocJitsu
dispatches that matched CPU GEMM and preserved D padding. On 256×256×224,
the 64×64 PGR1 global and LDS transpose images issued 6,080 and 5,184
global-memory instructions respectively. The LDS variant issued 2,688 LDS
instructions. Compare the images with GPU event timing before choosing a
default. [All 152 modeled dispatches for 38 images](k0-gfx1250-model.tsv)

## gfx1250 memory and wait checks

All 628 gfx1250 images passed checks with rocJitsu's global-memory bounds
observer enabled. The K0 cases cover edge and full tiles, active beta,
K tails and distinct pointer-array batches. The K1 cases cover both
grouped routes on the aligned, skewed and 129-record fixtures. The race
detector ran separately on two launches per image and reported zero
races in each. [Results by image hash](gfx1250-memory-audit.tsv)

| Kernel | Images | Bounds-checked launches | Race-checked launches |
| --- | ---: | ---: | ---: |
| K0 | 432 | 3,456 | 864 |
| K1 | 196 | 1,176 | 392 |

The static wait checker reported 1,926 possible reads of an outstanding
load at indirect output-register moves. Each flagged register lay outside
the eight registers the output loop can select. For example,
`v_movrels_b32_e32 v18, v8` can read `v8` through `v15` in this
loop, and the report named `v57`. The emitted-count analysis also
identified six waits stricter than the modeled dependency and 2,940
emitted waits with no dependency attributed by the model. The CPU audit
keeps those instructions; the detector's coverage depends on the
paths executed in the fixtures.

## gfx1250 long reductions

All 628 images also passed 2,120 buffer-checked CPU dispatches with
operands above 4 GiB and non-repeating FP16 inputs. K0 ran a full tile at
K=4096, then a K=4097 tail with shifted A, shifted B and odd strides.
K1 ran a full tile at K=2016 and four K=4097 cases in both grouped
routes. Those cases check steady-state prefetch and the final K element
after many more blocks than the short prefetch fixtures.
[Per-image checks and output counts](gfx1250-long-k.tsv)

With the same raw replay executable used above, set `long_config` to a
copy of `gfx1250_mi455x.json` with `max_ticks` set to `2000000` so the
long dispatches have time to finish. Set `image`, `symbol` and `tile`
from the compiled profile. The K0 tile is 32×32, 32×64, 64×32 or 64×64.
The K1 tile is 16×16, 16×32, 32×16 or 32×32.

```bash
TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$long_config" "$image" "$symbol" --gfx1250-k0-long-k "$tile"

TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$long_config" "$image" "$symbol" --gfx1250-k1-long-k "$tile"
```

## gfx1250 grouped record counts

Each of the 196 K1 images passed both packed and external routing for
18 group record counts from 1 through 129. The data includes distinct
addresses above 4 GiB, records with empty M or N, multi-tile batches,
active beta and null operands at K=0. The 7,056 launches
matched 82,947,592 CPU GEMM outputs and preserved
50,268,120 padding slots.
[Checks per image](k1-gfx1250-record-boundaries.tsv)

All 196 K1 images also passed a combined 165,424 partial-grid launches
across packed and external routes. The 134,000 regular mapping launches
varied the workgroup prefix, signed block order and XCC stripe. Another
31,424 launches stopped immediately before, at or after selected record
boundaries in groups of up to 129 records. Each check compared the written
tiles with CPU GEMM and required every unlaunched tile to retain its
original contents. [Mapping results per image](k1-gfx1250-mapping.tsv)

## gfx1250 grouped reduction tails

Every one of the 196 K1 images passed 5,376 launches across packed and
external arguments. The suite checks every K from 0 through 223 on four
full or edge tile shapes and three stride layouts. It includes active
beta, a grouped record with a masked tail, null operands at alpha zero
and matrix addresses above 4 GiB. The 1,053,696 dispatches matched
1,825,119,744 CPU GEMM values and preserved 795,239,424
padding slots. [Exact image proofs](k1-gfx1250-all-tail.tsv)

### Shifted operands and prefetch

All 196 gfx1250 K1 images passed an additional 423,360
launches across both launch routes. The suite varies the output shape,
K-block boundaries through K=513, odd strides, and the start address
of each operand independently. It checks 775,619,280
CPU GEMM values and 321,481,440 padding slots.
[Checks per image](k1-gfx1250-shifted-prefetch.tsv)

## Simulator configuration

The verification uses rocJitsu's functional mode at the pinned revision.
A pilot with the clocked configuration reached the simulation limit on
four shortlist images. A scalar one-tile control also failed to complete
in that configuration. These runs supply no GPU performance measurement.
