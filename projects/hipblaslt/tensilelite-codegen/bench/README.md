# K0 and K1 GPU benchmarks

[Expanded generator coverage and CPU replay results](results/llvm-coverage-20261219/README.md)

[Group staging and prefetch on gfx942](results/llvm-coverage-20261219/gfx942-k1-four-device.md) · [Five matched gfx950 row 165 arms](results/llvm-coverage-20261219/gfx950-stream-k-hhs-wide128-workspace-quad.md) · [gfx1250 eight-part reduction](results/llvm-coverage-20261219/gfx1250-static-row246-parallel.md)


Build the 48 K0 variants, check K1 and K0 against installed hipBLASLt and CPU
GEMM on the gfx90a machine, then time the K0 matrix. K1 uses its own runner
for packed and external grouped launches. [Run the full comparison](#verify-k1-and-k0-then-time-the-k0-matrix)

[Current CPU-verified images and GPU commands](results/k0-k1-cpu-campaign-20261218/README.md)

[gfx950 row 162 correctness and timing](results/k0-k1-gpu-shortlists-20261218/README.md#verify-and-time-gfx950-stream-k-row-162)

## Sweep GPU kernel techniques

Build the variants on the development CPU or on the GPU host. Run the
correctness and GPU timing commands on a machine with the matching ROCm
device. The runner checks every workload against CPU GEMM and, by default,
the installed hipBLASLt solution before it records timings.

| Kernel technique | What the sweep can change |
| --- | --- |
| Global loads and prefetch | Scalar, wide A and B, wide A only, wide B only. Prefetch depths 0, 1, and 2. |
| LLVM compilation | Device LTO on and off, AMDGPU backend O1 and O2, and the three gfx90a machine schedulers. These are device-code settings. |
| LDS publication | Default, early publication, and alternating load registers at prefetch 2 on both-wide gfx90a. |
| K tails | Wide loads for complete blocks followed by a scalar tail at prefetch 1 on both-wide gfx90a. |
| LDS layout | Existing per-operand padding or a compact two-bank layout. On K0, compact reduces fixed LDS from 12,672 to 8,192 bytes. Compare GPU time to see whether the smaller allocation outweighs any change in bank conflicts. |

From the codegen directory, use `bench=bench` and set `out` to a fresh run directory.
Set `ROCM_PATH` and `CXX` for the installed ROCm SDK and host compiler. The
commands below select the complete supported gfx90a K0 sweep.

```sh
python3 "$bench/gfx90a.py" build --target gfx90a --matrix \
  --staging scalar --staging wide --staging wide-a --staging wide-b \
  --backend-opt 1 --backend-opt 2 \
  --scheduler default --scheduler max-ilp --scheduler iterative-minreg \
  --compare-early-publish --compare-alternating --compare-wide-k-tail \
  --compare-compact-lds --generation-rounds 5 --output "$out/k0-images"

python3 "$bench/gfx90a.py" run --manifest "$out/k0-images/manifest.json" \
  --time-hipblaslt --batch-timing --rounds 31 \
  --case aligned --case k-tail --case large --output "$out/k0-gpu"
```

Set `--cpu-only` in place of `--time-hipblaslt` when a catalog cannot
supply the installed reference. The GPU variants still have to match the
CPU oracle. GPU timing uses stream events and a repeat of the baseline
image to show timing variation. The optional `--generation-rounds` records
host wall time for generation, assembly and linking. Every timed rebuild
must reproduce the same artifacts. `generation-vs-gpu.tsv` joins the
costs and GPU timings by variant and code-object hash. The manifest and
result JSON record the host toolchain and GPU identity. If LLVM drops the
partial-wait schedule that defines an early-publication variant, the
manifest records that variant and the validation failure under
`rejected_profiles`. Add `--keep-observed-schedules` to retain the
ABI-checked images LLVM actually emitted. The manifest records
`schedule_status: observed` and the specific missing schedule property.
These images go through the same numerical checks before timing. Use
`python3 "$bench/analyze-gfx90a-k0.py" --manifest "$out/k0-images/manifest.json" --run-dir "$out/k0-gpu"`
to compare matched settings and their interactions, including the LDS layout.

For grouped K1, pass the generator from the build profile you want to
measure. Its receipt includes generation cost and the packed and external
record timings for the same image. The K1 runner supports gfx90a, gfx942,
gfx950, gfx1100 and gfx1250.

```sh
python3 "$bench/gfx90a-k1.py" --target gfx90a \
  --generator "$out/k0-images/build/wide-lto-off/generator-llvm-ordinary" \
  --generation-rounds 5 --rounds 31 --output "$out/k1-gpu"
```

On MI300-series hardware, use `--target gfx942` with the same generator.
Use `--build-only` to assemble and link the gfx942 image and check its
144-byte argument layout on the CPU. On the GPU, use `--cpu-only` if
installed hipBLASLt cannot supply the grouped reference. Both launch routes
must match CPU GEMM before the runner reports timings.

K1 uses the shared grouped implementation with its own launch shape. The
K0-specific staging, publication, tail and LDS flags leave K1 unchanged.
Use its LTO and backend build profiles for comparisons. The larger-tile
LLVM diagnostics and rocKE split-K keep their separate launch and
benchmark paths. [Larger tiles](#performance-of-diagnostic-llvm-geometries-on-mi350x)
[rocKE comparison](#compare-the-rocke-split-k-prototype-on-gfx942-and-gfx950)

The full gfx90a K0 compiler matrix has an offline assembly and launch ABI audit for all four O1/O2 and device LTO combinations. [Results and replay](results/gfx90a-k0-compiler-matrix-20261217/README.md)

## Paired K0 and K1 GPU runs

Use the same ROCm SDK for generating the code object and checking its
launch metadata. On the GPU host, set `ROCM_PATH` and `CXX` as described
below. In a transferred bundle, run `sha256sum -c SHA256SUMS` before HIP
loads any images.

```sh
python3 bench/gfx90a.py verify --manifest "$k0_manifest" --output "$out/k0-check"
python3 bench/gpu-run.py k0 screen --manifest "$k0_manifest" --output "$out/k0-screen"
python3 bench/gpu-run.py k1 screen --manifest "$k1_manifest" --output "$out/k1-screen"
```

Use `--cpu-reference` on `gpu-run.py` and `--cpu-only` on
`gfx90a.py verify` when the installed catalog cannot supply a comparator.
Both modes launch every selected generated kernel on the GPU. Use
`confirm` in a separate session for the holdout and larger sample count.
Structured receipts identify the exact image manifest and preserve the
same-image repeat. K1 saves packed and external route samples separately
and checks every image before and after timing. K1 manifests use
`version: 1`, `target`, `baseline` and a `profiles` object. Each profile
names a relative `file` and its `sha256`. Preserve the build-only
generation receipt with each profile for later cost comparison.

### Verify K0 pointer-array batches

Use the regular gfx90a K0 manifest. This check runs only the two pointer-array
fixtures. Each A, B, C and D table refers to a separate allocation per
batch. The kernel adds byte offsets of 4, 8, 16 and 12 respectively.
The fixtures use beta-active outputs, and one also uses stagger 16.
The installed hipBLASLt comparison uses the same matrix values through
its strided interface. The LLVM image exercises the pointer-array packet.

```sh
python3 bench/gfx90a.py verify --manifest "$k0_manifest" \
  --pointer-array --device "${HIP_DEVICE:-0}" --output "$out/k0-pointer-array"
```

Output padding and allocation guards are checked. The CPU replay also
points batch 1 at batch 0's A allocation and confirms the output oracle
detects the mistake without changing the first batch.

### Verify K0 split-K workspaces

Use `--split-workspace` with the regular manifest to launch split-two K0
and check every FP32 element in both workspace planes. This uses two
batches, a tile edge, both split schedules, and a short-K case with one
empty split. Allocation guards must survive. The host applies alpha and
beta to the observed workspace and compares D with CPU GEMM and the
installed hipBLASLt result for the same GEMM.

```sh
python3 bench/gfx90a.py verify --manifest "$k0_manifest" \
  --split-workspace --device "${HIP_DEVICE:-0}" --output "$out/k0-split-workspace"
```

With no conversion image supplied, the fixture models the final epilogue
on the CPU. To verify final D from the original conversion helper on
gfx90a, pass the isolated linked code object:

```sh
python3 bench/gfx90a.py verify --manifest "$k0_manifest" \
  --split-workspace --conversion-image "$conversion_hsaco" \
  --device "${HIP_DEVICE:-0}" --output "$out/k0-split-with-conversion"
```

The runner checks the code object's target, exports and 128-byte host
argument layout, then records its SHA-256 and the conversion result for
every image and case. The CPU model and the installed full GEMM remain
independent checks. [Original writer helper and build evidence](results/gfx90a-split-conversion-20261217/README.md)

### Verify K0 direct epilogues with unused operands

Use `--direct-epilogue` to check beta zero with null C, alpha zero with
null A and B, and active beta with separate C/D layouts. All three use
partial tiles, two batches and output-padding sentinels. The installed
reference receives valid buffers for the same mathematical operation.

```sh
python3 bench/gfx90a.py verify --manifest "$k0_manifest" \
  --direct-epilogue --device "${HIP_DEVICE:-0}" --output "$out/k0-direct-epilogue"
```

For a separate grouped holdout, run the same K1 image matrix with
`--skewed-records`. Its nine records cover 116 workgroups, with individual
records spanning one to 60 workgroups. It exercises partial tiles, later
record boundaries, uneven reductions, strided batches, and active beta.

```sh
python3 bench/gfx90a-k1.py --manifest "$k1_manifest" --target gfx90a \
  --skewed-records --device "${HIP_DEVICE:-0}" --rounds 0 --output "$out/k1-skewed-check"
```

After correctness passes, use a fresh output directory and
`--warmups 10 --rounds 101` for paired timing. Save this separately from
the three-record comparison. The CPU packet test checks both record layouts
and the exact packed prefix, and the linked CPU replay checks numerical
output for both routes.

On a local MI210, both routes passed all nine records with LTO on and
off. Across 101 timing rounds, launch position dominated the small
differences between images. The position-matched result remains close
to the identical-image control.
[MI210 holdout results](results/gfx90a-k1-skewed-20261217/README.md)

### Compare gfx950 K0 workgroup sizes

The 32×64 experiment keeps the K depth at 32, prefetch at two blocks
and wide A/B staging. The 512-thread control assigns one 16×16 output
fragment to each wave. The 256-thread candidate assigns two adjacent
fragments to each wave and shares its A operand between them. The
generator defaults to the original 32×32 tile.

| K0 tile | Threads per group | Waves for 4096³ | LDS per group | VGPRs per thread, LTO off / on |
| --- | ---: | ---: | ---: | ---: |
| 32×32 | 256 | 65,536 | 12,672 B | 72 / 76 |
| 32×64 control | 512 | 65,536 | 14,976 B | 63 / 63 |
| 32×64 candidate | 256 | 32,768 | 14,976 B | 120 / 116 |

All six code objects use the 176-byte launch packet and zero scratch.
The candidate dispatches half as many waves as the control for this
shape and uses more registers per thread. Measure both before choosing
a geometry. The published MI350X and MI355X results cover the first
two rows. [Branch-built MI350X results](results/gfx950-k0-32x64-confirm-20261217/README.md)

Build the three images with the same compiler settings, verify them
against CPU GEMM and the installed hipBLASLt on gfx950, then compare
paired timings against the 512-thread control.

```sh
python3 bench/gfx90a.py build --target gfx950 --staging wide --prefetch 2 \
  --lto off --include-32x64-256 --generation-rounds 5 --output "$out/gfx950-geometry"
python3 bench/gfx90a.py verify --manifest "$out/gfx950-geometry/manifest.json" \
  --output "$out/gfx950-geometry-verify"
python3 bench/gfx90a.py run --manifest "$out/gfx950-geometry/manifest.json" \
  --baseline wide-p2-lto-off-32x64 --case large --case k-tail --time-hipblaslt \
  --warmups 10 --rounds 31 --output "$out/gfx950-geometry-timing"
```

The runner checks the linked launch layout, image hash and workgroup
size. For a CPU preflight, build the
[rocJitsu direct replay](#verify-gfx1250-k0-and-k1-in-rocjitsu)
and set `vm.target` to `"gfx950"` in a copy of its functional
`gfx950_mi350x.json` config. Use the geometry's actual workgroup size.

```sh
image="$out/gfx950-geometry/wide-p2-lto-off-32x64-256"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "$image.s")
"$rocjitsu_build/gfx1250_gemm_replay" "$gfx950_profile" "$image.hsaco" "$symbol" --gfx950-32x64 256
```

Each 32×64 image passed the same nine rocJitsu cases with LTO off and
on. These cover separate matrix pointers per batch, positive K tails,
stagger, beta, and output columns around fragment boundaries. The
CPU GEMM comparison detects an intentionally wrong second-batch A
pointer. The linked-IR CTests also check the direct epilogue and both
split-K workspace schedules, including an empty split.

### Compare 16- and 32-element MFMA on the 256-thread tile

Use `--include-32x64-mfma32` in place of `--include-32x64-256` to add
the fourth image. Both 256-thread images use the same 32×64 tile,
32-element K block, two-block prefetch, LDS allocation and launch
packet. The wider MFMA consumes eight A and eight B values per lane
and completes the K block with one instruction per 16×16 fragment.
The control consumes four values per operand and needs two
instructions per fragment.

| 32×64 tile, 256 threads | Wave MFMA instructions for 4096³ | VGPRs per thread, LTO off / on | Scratch |
| --- | ---: | ---: | ---: |
| MFMA K=16 | 16,777,216 | 120 / 116 | 0 B |
| MFMA K=32 | 8,388,608 | 124 / 120 | 0 B |

The counts follow from 8,192 workgroups, four waves per group, two
output fragments per wave and 128 reduction blocks. The wide-MFMA
images assembled and passed rocJitsu and its static wait checker
with LTO off and on. The six earlier assemblies, objects and linked
images reproduced byte for byte. On MI355X, MFMA K=32 halved the
MFMA count but took 6.99% more GPU time than MFMA K=16 on 4096³
with the explicit library comparator. Both 256-thread images passed
all 15 workloads and took longer than the 512-thread 32×64 control
on both timed workloads.
[MI355X timing and hardware counters](results/gfx950-k0-fragments-20261217/README.md)

For an isolated timing comparison, point `--baseline` at
`wide-p2-lto-off-32x64-256` and look at
`wide-p2-lto-off-32x64-256-mfma32`. Reuse the preceding rocJitsu
command with the wide-MFMA image name and the same 256 work-items.

### Compare gfx950 K0 LDS B padding

The 8-byte candidate removes the bank conflicts seen with 32 bytes
in rocJitsu. See the CPU GEMM results and counts for aligned, K-tail,
misaligned K-tail and N-edge workloads. [gfx950 padding sweep](results/gfx950-k0-lds-padding-20261217/README.md)

```sh
python3 bench/gfx90a.py build --target gfx950 --staging wide --prefetch 2 \
  --lto off --lto on --include-32x64-mfma32 --lds-b-padding 8 \
  --output "$out/gfx950-lds-padding"
cmake --build "$rocjitsu_build" --target gfx1250_gemm_replay \
  rocjitsu_plugin_instruction-mix_so rocjitsu_plugin_lds-banks_so --parallel
LD_LIBRARY_PATH="$rocjitsu_build:${LD_LIBRARY_PATH:-}" \
  python3 bench/gfx950-lds-profile.py \
    --manifest "$out/gfx950-lds-padding/manifest.json" \
    --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
    --rocjitsu-config "$rocjitsu_src/configs/gfx950_mi350x.json" \
    --output "$out/gfx950-lds-profile"
```

The profiler checks CPU GEMM and output padding before writing
`profile.tsv`. Each case directory includes the simulator's raw
instruction counts and bank report. To replay the full padding sweep,
repeat `--lds-b-padding` for each multiple of 8 from 0 through 96.

For an isolated GPU comparison, use the same LTO setting for each
image and compare `wide-p2-lto-off-32x64-256-mfma32-padb8` against
`wide-p2-lto-off-32x64-256-mfma32` with the hardware commands above.

### Compare gfx950 K0 K-tail staging

Add both `--lds-tail` options to build the guarded and separate-tail
profiles alongside the controls. Both preserve the wide staging
path for complete K blocks when the strides and tile are aligned.
[gfx950 K-tail results](results/gfx950-k0-lds-tail-20261217/README.md)

```sh
python3 bench/gfx90a.py build --target gfx950 --staging wide --prefetch 2 \
  --lto off --include-32x64-mfma32 --lds-b-padding 8 \
  --lds-tail guarded --lds-tail separate --output "$out/gfx950-k-tail"
python3 bench/gfx90a.py run --manifest "$out/gfx950-k-tail/manifest.json" \
  --baseline wide-p2-lto-off-32x64-256-mfma32-padb8 \
  --case aligned --case k-tail --case n-edge --time-hipblaslt \
  --warmups 10 --rounds 31 --output "$out/gfx950-k-tail-timing"
```

The runner verifies all profiled images against CPU GEMM and
hipBLASLt before collecting any samples. On a CPU, the preceding
rocJitsu profiler accepts the same build manifest.

### Compare gfx950 K0 transposing LDS reads

Add `--lds-b-read transpose` to build the LLVM transposing-read
profiles alongside the scalar B read controls. Keep the tile, K
depth, prefetch and B padding fixed for each comparison.
[gfx950 transposing LDS results](results/gfx950-k0-lds-transpose-20261217/README.md)

```sh
python3 bench/gfx90a.py build --target gfx950 --staging wide --prefetch 2 \
  --lto off --include-32x64-mfma32 --lds-b-padding 8 --lds-b-read transpose \
  --output "$out/gfx950-lds-transpose"
python3 bench/gfx90a.py run --manifest "$out/gfx950-lds-transpose/manifest.json" \
  --baseline wide-p2-lto-off-32x64-256-mfma32-padb8 \
  --case aligned --case k-tail --case n-edge --time-hipblaslt \
  --warmups 10 --rounds 31 --output "$out/gfx950-lds-transpose-timing"
```

## CPU generation and code reuse on gfx950

The standalone comparison measures native, hybrid and whole-function LLVM generation for K0, grouped K1 and the 16×16 control. It includes build times, API and CLI timings, and the linked C++ inventory. [Comparison and replay](results/gfx950-llvm-delivery-20261217/README.md)

### Profile and time gfx950 with host BOLT

Use the same pair of Release builds configured for host BOLT and device
LTO on and off. From an otherwise idle x86-64 host, run:

```sh
cmake --build "$build_on" --target gfx950-host-bolt
```

The target trains on gfx950 K0 and K1. It applies the merged device-LTO-off
profile to both host executables and checks each against its corresponding
stock LLVM build. It verifies K0 prefetch 0, 1 and 2 and grouped K1 through
assembly, ELF and HSACO. The separate gfx950 ABI check uses the original
K0, K1 and 16×16 control captures. See the printed run directory under
`$build_on/host-bolt-gfx950/` for parity artifacts and paired CPU timings.
[Profile and timing results](results/gfx950-host-profile-20261217/README.md)

## Match the build environment on gfx90a

Use these versions to reproduce the offline build on an Ubuntu 24.04 x86-64
gfx90a machine. The host Clang compiles the C++ generator and benchmark
programs. The ROCm LLVM libraries linked into the generator lower kernels to
AMDGPU assembly. Use the matching ROCm tools to assemble and link the code
objects.

| Component | Version used |
| --- | --- |
| Host C++ compiler | Ubuntu Clang **20.1.2**, package `1:20.1.2-0ubuntu1~24.04.3`, C++20 |
| Host C++ standard library | GCC 14 libstdc++ headers from `libstdc++-14-dev` **14.2.0-4ubuntu2~24.04.1** |
| Host linker | GNU Binutils **2.42**, package `2.42-4ubuntu2.11` |
| Build and scripting | CMake **3.28.3**, GNU Make **4.3**, Python **3.12.3** |
| AMDGPU compiler and LLVM libraries | ROCm **7.2.4**, AMD LLVM **22.0.0git**, build **26084**, LLVM commit `f58b06dce1f9c15707c5f808fd002e18c2accf7e` |
| AMDGPU assembler and linker | ROCm `llvm-mc` **22.0.0git** and AMD LLD **22.0.0**, from the same LLVM build |
| GPU comparison packages | ROCm **7.2.4**, HIP **7.2.53211** and hipBLASLt **1.2.2** with its gfx90a solution library |

The offline checks compiled against the listed HIP and hipBLASLt headers. The
gfx90a run records the HIP driver and runtime, hipBLASLt revision, and the
actual solution selected for each comparison workload.

On Ubuntu 24.04, register AMD's ROCm 7.2.4 Noble package feed and use the gfx90a
machine's working AMDGPU driver. These package versions select the same SDK and
the matching runtime libraries for the comparison. The LLVM development package
supplies `llvm-config` and the static AMDGPU and LTO libraries.
[AMD's Ubuntu installation instructions](https://rocm.docs.amd.com/projects/install-on-linux/en/docs-7.2.4/install/install-methods/package-manager/package-manager-ubuntu.html)

```sh
llvm_package=22.0.0.26084.70204-93~24.04
hip_package=7.2.53211.70204-93~24.04
hipblaslt_package=1.2.2.70204-93~24.04
sudo apt install \
  "rocm-core=7.2.4.70204-93~24.04" \
  "rocm-llvm=$llvm_package" "rocm-llvm-dev=$llvm_package" \
  "hip-runtime-amd=$hip_package" "hip-dev=$hip_package" \
  "hipblaslt=$hipblaslt_package" "hipblaslt-dev=$hipblaslt_package" \
  "hipblas-common-dev=1.4.0.70204-93~24.04" \
  "rocminfo=1.0.0.70204-93~24.04"

sudo apt install \
  'clang-20=1:20.1.2-0ubuntu1~24.04.3' \
  'g++-14=14.2.0-4ubuntu2~24.04.1' \
  'libstdc++-14-dev=14.2.0-4ubuntu2~24.04.1' \
  'binutils=2.42-4ubuntu2.11' 'cmake=3.28.3-1build7' \
  'make=4.3-4.1build2' python3 libzstd-dev zlib1g-dev libxml2-dev
```

If the configured Ubuntu archive has superseded a host package, pull the
listed versions from an Ubuntu package snapshot.
[Ubuntu Snapshot Service](https://snapshot.ubuntu.com/)

## Verify K1 and K0, then time the K0 matrix

Paste this block on the gfx90a machine after installing the packages above.
It checks the toolchain, fetches the branch into a fresh checkout and saves
the exact source commit in `revision.txt`. Set `export HIP_DEVICE=1` first
if your gfx90a has HIP device index 1. Set `TENSILELITE_REVISION` to a
previous run's commit to reproduce that revision.

```bash
bash <<'BASH'
set -euo pipefail

rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
host_cxx=/usr/bin/clang++-20
llvm_bin="$rocm/lib/llvm/bin"
device="${HIP_DEVICE:-0}"
revision="${TENSILELITE_REVISION:-refs/heads/codex/tensilelite-llvm-codegen}"
fork=https://github.com/davidd-amd/rocm-libraries.git
export LC_ALL=C
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

expect_version() {
  local expected=$1 actual
  shift
  actual=$("$@")
  if [[ "$actual" != *"$expected"* ]]; then
    printf 'Expected %s from %s\nGot %s\n' "$expected" "$*" "$actual" >&2
    return 1
  fi
  printf '%s\n' "${actual%%$'\n'*}"
}

# Check the host compiler, ROCm tools and runtime packages.
. /etc/os-release
if [[ "$ID" != ubuntu || "$VERSION_ID" != 24.04 || "$(uname -m)" != x86_64 ]]; then
  printf 'Expected Ubuntu 24.04 x86-64\n' >&2
  exit 1
fi
expect_version 'Ubuntu clang version 20.1.2 (0ubuntu1~24.04.3)' "$host_cxx" --version
gcc_info=$("$host_cxx" -v -E -x c++ /dev/null 2>&1 >/dev/null)
grep -E '^Selected GCC installation: .*x86_64-linux-gnu/14$' <<<"$gcc_info"
expect_version '14.2.0-4ubuntu2~24.04.1' dpkg-query -W -f='${Version}' libstdc++-14-dev
expect_version 'cmake version 3.28.3' cmake --version
expect_version 'GNU Make 4.3' make --version
expect_version '2.42' ld --version
expect_version 'Python 3.12.3' python3 --version
expect_version '7.2.4' cat "$rocm/.info/version"
expect_version '22.0.0git' "$llvm_bin/llvm-config" --version
expect_version 'roc-7.2.4 26084 f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$llvm_bin/clang++" --version
expect_version 'AMD LLVM version 22.0.0git' "$llvm_bin/llvm-mc" --version
expect_version 'AMD LLD 22.0.0' "$llvm_bin/ld.lld" --version
expect_version '22.0.0.26084.70204-93~24.04' dpkg-query -W -f='${Version}' rocm-llvm-dev
for package in hip-runtime-amd hip-dev; do
  expect_version '7.2.53211.70204-93~24.04' dpkg-query -W -f='${Version}' "$package"
done
for package in hipblaslt hipblaslt-dev; do
  expect_version '1.2.2.70204-93~24.04' dpkg-query -W -f='${Version}' "$package"
done

# Check for gfx90a and fetch the source.
run_dir=$(mktemp -d "$HOME/tensilelite-gfx90a.XXXXXX")
printf 'Run directory: %s\n' "$run_dir"
"$rocm/bin/rocminfo" > "$run_dir/rocminfo.txt"
grep -m1 -E 'Name:[[:space:]]+gfx90a([[:space:]]|$)' "$run_dir/rocminfo.txt"
git init -q "$run_dir/src"
git -C "$run_dir/src" fetch --depth=1 "$fork" "$revision"
git -C "$run_dir/src" checkout --detach FETCH_HEAD
cd "$run_dir/src"
git rev-parse HEAD > "$run_dir/revision.txt"

bench=projects/hipblaslt/tensilelite-codegen/bench
manifest="$run_dir/matrix/manifest.json"
gpu_args=(--rocm "$rocm" --compiler "$host_cxx" --device "$device")

# Build all 48 K0 variants.
python3 -B "$bench/gfx90a.py" build --rocm "$rocm" --compiler "$host_cxx" \
  --output "$run_dir/matrix" --matrix \
  --staging scalar --staging wide --staging wide-a --staging wide-b \
  --backend-opt 2 --backend-opt 1

# Verify both K1 launch formats and every K0 variant before timing.
python3 -B "$bench/gfx90a-k1.py" "${gpu_args[@]}" --rounds 0 \
  --generator "$run_dir/matrix/build/scalar/generator-llvm-ordinary" \
  --output "$run_dir/k1-verify"
python3 -B "$bench/gfx90a.py" verify "${gpu_args[@]}" \
  --manifest "$manifest" --output "$run_dir/k0-verify"

# Time all 48 K0 variants and installed hipBLASLt on all 15 workloads.
python3 -B "$bench/gfx90a.py" run "${gpu_args[@]}" \
  --manifest "$manifest" --output "$run_dir/k0-timing" \
  --time-hipblaslt --warmups 10 --rounds 101

printf 'Results: %s\n' "$run_dir"
BASH
```

The block stops on the first failure. K1 prints that its packed and external
outputs match installed hipBLASLt and CPU GEMM. K0 reports 15 passing workloads
with all 48 variants checked on each one. The timing command repeats those K0
checks before it records the first sample.

| Output | What it records |
| --- | --- |
| `revision.txt`, `rocminfo.txt` | Exact source commit and detected GPU agents |
| `matrix/manifest.json` | Build source commit, tool versions, and hashes for the generator and linked code objects |
| `k1-verify/verification.json` | Packed and external grouped results, GPU runtime and selected hipBLASLt solution |
| `k0-verify/verification.json` | Correctness and selected hipBLASLt solution per workload |
| `k0-timing/results.json`, `k0-timing/*.tsv` | Build and runner source commits, timing summaries, and raw launch samples |

`gfx90a.py build` records the checkout's `source_commit` and whether the
codegen directory has tracked edits in `source_dirty`. The `run` command
copies those fields from the build manifest and records its own checkout
as `runner_source_commit` and `runner_source_dirty`. Both commands require
`--source-commit` with the full Git commit ID when run from a staged archive.
The dirty state is unknown for archives. Older manifests may lack build
provenance.

## BOLT profiling of the native wait-pass test executable

This CPU-only experiment measures the x86-64 wait-pass test executable
in native mode before and after optimization with LLVM BOLT 19.1.1.
The experiment uses the ordinary generator as the stock LLVM reference
for exact output checks with device LTO on and off.
[BOLT usage and requirements](https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/bolt/README.md#usage)

Configure two Release build directories using the pinned ROCm SDK and the
[standalone build settings](../README.md#k0-k1-and-the-1616-control-built-with-rocm-llvm).
Enable `TL_VERIFY_LLVM_WAIT_PASS_ADAPTER` and `TL_ENABLE_LLVM_K0_WIDE_STAGING`
in both. Use the same toolchain and K0 settings in both directories.
The opt-in setting adds host relocations to the wait adapter. From the
codegen directory, point `build_off` and `build_on` to those
directories and rerun configuration with the settings below.

```sh
cmake -S . -B "$build_off" -DTL_ENABLE_HOST_BOLT=ON -DTL_ENABLE_LLVM_LTO=OFF
cmake -S . -B "$build_on" -DTL_ENABLE_HOST_BOLT=ON -DTL_ENABLE_LLVM_LTO=ON \
  -DTL_BOLT_LTO_OFF_BUILD="$build_off"
cmake --build "$build_on" --target gfx90a-host-bolt
```

CMake looks for `llvm-bolt-19` and `merge-fdata-19` or their unversioned
names. Set `TL_LLVM_BOLT` and `TL_LLVM_MERGE_FDATA` to absolute paths
if needed. The target builds both generator pairs, trains on K0 and K1
with device LTO off, and applies the merged profile to both adapters.
Full instrumentation of the LTO-on executable crashed with BOLT 19.1.1.
Restricting instrumentation to hot functions worked in a follow-up.
Direct and supplemented profiles both preserved the output bytes.
Across two timing runs, neither showed a consistent gain over the shared profile.

The target matches full assembly, ELF, linked HSACO, and launch ABI against
stock LLVM before measuring CPU time. It verifies every timed assembly
with device LTO on and off across K0 prefetch 0, 1 and 2 and K1. For
consistent comparisons, run it on an otherwise idle host. The default
is 48 paired rounds. Set `TL_BOLT_BENCHMARK_ROUNDS` to change it.
Each run prints a fresh directory under `$build_on/host-bolt/` containing
the optimized binaries, checked artifacts and raw `timings.tsv`.
The sibling CPU activity for each timing case is in `timing-context.tsv`.
On the test host, keeping the sibling busy increased median K0 CPU time by about 25%. [SMT timing experiment](results/gfx90a-timing-smt-20261216/README.md)
The target reuses verified BOLT outputs when the adapter executables,
BOLT tools and artifact producer match. Editing the timing or test
workflow keeps those artifacts available. Warm preparation took over 99% less time than cold preparation. Both runs
repeated all eight stock artifact checks and used 32 paired rounds per case.
A warm rerun repeated all eight checks and measured lower CPU time with BOLT.
[Final warm timing results](results/gfx90a-bolt-cache-20261216/post-reuse-host-summary.tsv)
[Artifact hashes](results/gfx90a-bolt-cache-20261216/verification.tsv)
[Timings](results/gfx90a-bolt-cache-20261216/timings.tsv)
[CPU activity](results/gfx90a-bolt-cache-20261216/timing-context.tsv)

Set `TL_BOLT_REUSE_ARTIFACTS=OFF` to collect a fresh training profile and
rebuild both optimized executables.
The opt-out check rebuilt both BOLT binaries and repeated all eight parity
checks with 16 timing rounds per case.
[Opt-out verification](results/gfx90a-bolt-cache-20261216/opt-out-verification.tsv)

A four-request training experiment included all K0 prefetch settings
and K1. It measured device-LTO-on savings in K0 prefetch 2 and K1
across two separate timing batches.
[Profile coverage measurements](results/gfx90a-bolt-profile-coverage-20261216/README.md)

On the Ryzen AI 7 PRO 350 test host, BOLT reduced median paired CPU time
by 10.4–13.9% with device LTO on and 11.8–12.8% with it off. The
comparison used 48 interleaved rounds per request and timed each complete
CLI process. Both adapter binaries ran with LLVM's wait pass disabled.

The BOLT executables also matched the independent stock LLVM generator's
full assembly, assembled ELF and linked HSACO for K0 prefetch 0, 1 and 2
and for K1. The default build still emits the original host executable.

### Where BOLT reduced CPU time

Separate phase-instrumented builds used the same LLVM pipeline and BOLT
profile. The table shows the median paired CPU-time reduction from
18 interleaved rounds per case.

| gfx90a request | Device LTO | IR optimization | AMDGPU backend |
| --- | --- | ---: | ---: |
| K0 prefetch 2 | On | 21.0% | 14.3% |
| K1 | On | 18.3% | 10.5% |
| K0 prefetch 2 | Off | 17.0% | 7.8% |
| K1 | Off | 17.2% | 8.6% |

The backend still took the most CPU time. LLVM pass timings identified
SelectionDAG instruction selection among its largest passes. A BOLT
build with function ordering disabled took longer than the existing layout across the four profiled cases. Alternative layouts,
huge pages, early IR simplification, and narrower DAG combiner settings
showed no consistent CPU gain. Disabling the DAG combiner changed every
tested assembly file, so the workflow keeps the existing LLVM passes
and BOLT settings.

The uninstrumented CMake target rerun measured a 9.3–12.7% end-to-end
CPU reduction over 48 pairs per case. K0 prefetch 0, 1 and 2 and K1 again
matched stock LLVM through assembly, ELF and linked HSACO in both builds.

### SelectionDAG time after BOLT

The later combine pass was the largest SelectionDAG phase in the BOLT
profile. The measurements used 24 fresh processes per case and the ROCm
7.2.4 SDK.

CPU symbol samples highlighted the instruction matcher, known-bit queries,
legalization, and topological ordering. Skipping either main combine pass
changed all eight outputs. Skipping combines on small DAGs, limiting
predecessor searches, and disabling individual load and store transforms
preserved the bytes without a consistent speedup. The source-order
scheduler also preserved the bytes and showed no consistent speedup.
The other five scheduler settings changed all eight outputs.

The stock settings remain in the generator. On revision `dfee6affe7a`,
the BOLT CMake workflow passed the assembly, ELF, HSACO and launch ABI
checks for both LTO modes and all four requests. The 48-pair CPU timing
rerun measured a 9.8–11.8% cut from BOLT across the eight cases.

### Rechecking node legality after DAG legalization

The post-legalization combiner recalculated the maximum legal store width
once per DAG, but none of the tested DAGs queried it. It also invoked
the legalizer on every node it visited. Across K0 prefetch 0, 1 and 2
and K1, each request made 6,410–8,508 calls without a reported node
replacement or updated node. Between 949 and 1,260 calls per request
visited register or target-constant nodes, which the legalizer accepts
immediately.
[Pinned ROCm DAG combiner](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/DAGCombiner.cpp)
[Pinned ROCm DAG legalizer](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/LegalizeDAG.cpp)

A separate host executable tested three changes alone and in combination.
The combiner calculated the store-width limit on first use, skipped the
legalizer for the two leaf opcodes, or used DAG mutation notifications
to recheck only inserted or updated nodes. The last change reduced
legalizer calls by 80–84% with the same DAG traversal. Each mode used
the same executable within each device LTO build. Both executables used
a fresh BOLT profile trained on K0 and K1 across all six modes.

None of the changes consistently reduced generation CPU time across
24 randomized rounds per request on a Ryzen AI 7 PRO 350. In 12 separate
rounds with nested LLVM timers, the post-legalization pass changes were
close to the timer's reporting resolution.

In a separate 48-pair K1 rerun, rechecking inserted or updated nodes reduced median CPU time with LTO on
and increased it with LTO off. The change was
faster in 26 of 48 rounds with LTO on and 14 of 48 rounds with LTO off.
The generator continues to use the SDK combiner. On revision
`3e727d885ff`, the separate 48-pair CMake workflow measured a 10.9–12.0%
CPU reduction from BOLT itself across the eight kernel and LTO combinations.

All six modes, including the control, produced repeatable full assembly
for K0 prefetch 0, 1 and 2 and K1 with LTO on and off. Each matched the
independent stock LLVM generator byte for byte through assembly, ELF and
linked HSACO. Launch ABI and machine wait checks also passed.

### DAG combiner before type legalization

Generic combines accounted for 506 of 628 CPU samples collected inside
the first combiner pass, or 76–84% per request. The sample set covers 80
fresh processes each for gfx90a K0 prefetch 2 and K1 with device LTO on
and off, using BOLT-optimized host executables. The two most frequently
sampled generic routines were `SimplifyDemandedBits` (49 samples) and
`computeKnownBits` (29 samples).
[Pinned ROCm DAG combiner](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/DAGCombiner.cpp)

`SimplifyDemandedBits` copies the input masks that track which bits and
vector lanes may be read. It replaces both masks with all-ones masks
when it has to account for multiple uses. The first probe borrowed the
input masks and created replacements only for the multiple-use case.
The second probe also reused any input mask that was already all ones.
Both experiments were scoped to the first DAG combiner pass.
[Pinned ROCm demanded-bit analysis](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/TargetLowering.cpp#L1161)

Neither probe consistently reduced generation CPU time across 32 randomized
rounds per request. All modes shared an executable within each device LTO
build. Both executables used a fresh BOLT 19.1.1 profile trained on K0 and K1
in all three modes. Separate pass measurements showed no median change
within the first combine pass at the timer's reporting resolution.

The BOLT CMake target reran on revision `2c52261bfba`. The BOLT wait
adapter and both probes produced repeatable output for K0 prefetch 0,
1 and 2 and for K1, with device LTO on and off. Full assembly, assembled
ELF, and linked HSACO matched the independent stock LLVM generator byte
for byte. Launch ABI and machine-wait checks also passed.

### SelectionDAG scheduling on gfx90a

Per-block setup and cleanup accounted for 181 of 500 CPU samples inside
SelectionDAG scheduling, or 31–45% per request. The sample set covers
80 fresh BOLT-optimized processes each for K0 prefetch 2 and K1 with
device LTO on and off. The next largest groups were the bottom-up
scheduling loop (94 samples), creation of scheduling units (90), and
insertion of dependency edges (84). The most sampled named function
was `getMinimalPhysRegClass` (55 samples).
[Pinned ROCm list scheduler](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/ScheduleDAGRRList.cpp)
[Pinned ROCm scheduling graph builder](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/ScheduleDAGSDNodes.cpp)

The scheduler allocates and zeroes two 21,260-entry arrays per block to
track live physical registers. One probe deferred allocation until it
had to store a live register or supply a dense array to a caller.
For K0 prefetch 2 and K1, that cut the number of arrays allocated by
74–81%. A separate probe cached copy costs by physical register and
value type within each block. That eliminated 49–52% of register-class
lookups for the same requests.

The tests shared an executable within each LTO build and a fresh BOLT 19.1.1
profile trained on both kernels in all three modes. In a second sweep,
scheduling savings from lazy allocation amounted to roughly 0.3% of full
generation time and were close to the pass timer's reporting resolution.
Full generation improved in three cases and regressed for K1 with LTO off.
Copy-cost caching showed no consistent end-to-end improvement.

The `gfx90a-host-bolt` CMake target reran on revision `bdc5487f4c3`.
The BOLT adapter and both probes produced repeatable assembly for
K0 prefetch 0, 1 and 2 and K1 with device LTO on and off. Full assembly,
assembled ELF, and linked HSACO matched stock LLVM byte for byte.
The launch ABI and machine wait checks also passed.

The replay patch targets the pinned ROCm LLVM sources. It selects the
control by default, lazy arrays with `TL_SCHED_MODE=candidate`, and
copy-cost caching with `TL_SCHED_MODE=alternative`. Set
`TL_SCHED_COUNTS=1` for operation counts. Codegen continues to use the
pinned SDK scheduler by default.
[Probe patch](results/gfx90a-selectiondag-scheduling-20261216/llvm-scheduler-probes.patch)

[Operation counts](results/gfx90a-selectiondag-scheduling-20261216/operation-counts.tsv)

### SelectionDAG pattern matching on gfx90a

Bytecode dispatch and pattern tests were the largest part of the
generated matcher, accounting for 160 of 463 matcher samples (35%).
Machine-node emission accounted for 119 samples. Backtracking and scope
management contributed another 118. The profile covered 80
BOLT-optimized processes each for K0 prefetch 2 and K1 with device LTO
on and off. It also captured 101 samples in instruction selection
outside the generated matcher.
[Pinned ROCm SelectionDAG matcher](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/SelectionDAGISel.cpp#L3255)

The first probe cached nested opcode and value-type switch destinations
in a 128-entry thread-local table. It decoded 65–75% fewer switch
entries for the four timed requests. The second probe built
backtracking snapshots directly in the scope stack, avoiding
5,131–5,308 extra snapshot copies per request. Both probes used the
same generated pattern tables and preserved the order of pattern tests.

Neither probe consistently improved CPU generation time against the control in the same executable. The tests used a
fresh BOLT 19.1.1 profile trained on both kernels in all three modes,
with 32 generation rounds and 16 separate instruction-selection timer
rounds per request on a Ryzen AI 7 PRO 350.

The selection timer includes selection work outside the interpreter.
The switch cache showed no improvement in that timer across the four
requests. Both changes are available as benchmark probes.

The `gfx90a-host-bolt` CMake target reran on revision `5e24de587a0`.
Both probes and the control matched independent stock LLVM byte for
byte for K0 prefetch 0, 1 and 2 and for K1, with device LTO on and off.
The comparisons covered full assembly, assembled ELF and linked
HSACO. Repeatability, launch ABI and machine wait checks also passed.

The replay patch applies to the pinned ROCm LLVM source. The probes
were built by linking the rebuilt `SelectionDAGISel` object into the
host wait adapter before the SDK's SelectionDAG archive. The control
is the default mode. `TL_MATCH_MODE=candidate` enables the switch cache
and `TL_MATCH_MODE=alternative` enables in-place scope snapshots.
`TL_MATCH_COUNTS=1` records operation counts.
[Probe patch](results/gfx90a-selectiondag-pattern-matching-20261216/llvm-matcher-probes.patch)
[Profile samples](results/gfx90a-selectiondag-pattern-matching-20261216/profile-samples.tsv)
[Operation counts](results/gfx90a-selectiondag-pattern-matching-20261216/operation-counts.tsv)

### SelectionDAG instruction emission on gfx90a

The BOLT profile covered 128 fresh processes each for K0 prefetch 2
and K1 with device LTO on and off. Instruction insertion and
postprocessing accounted for 171 of 539 samples (32%). The hottest
named routine was `getMinimalPhysRegClass` with 117 samples (22% of
emission). In this phase, `EmitCopyFromReg` calls it to choose the class
of a new virtual register or decide whether to keep a physical
register. It also calls it when the destination class is already known
and the copy is required regardless of the source class.
[Pinned ROCm instruction emitter](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/SelectionDAG/InstrEmitter.cpp)

The local batch tested six changes. It used `TL_EMIT_MODE` to select
individual changes and combinations. Add the mode values to combine
changes, or use 0 for the control.

| Mode | Change |
| ---: | --- |
| 1 | Skip register-class queries for physical operands where only virtual operands can require a copy. |
| 2 | Append the descriptor's implicit registers after explicit operands for fixed-arity instructions that meet the guard. |
| 4 | Reserve the virtual-register map for larger blocks before emission. |
| 8 | Skip insertion tracking when the DAG has no debug values or extra node metadata and call tracking is disabled. |
| 16 | Resolve the source register class only when it affects the copy or destination register. |
| 32 | Cache physical register-class lookups by register and value type within each block. |

The lookup guard alone reduced the hottest routine's calls by
29–35%. The cache alone reduced them by 51–53%. Together they took
the four timed requests from 90–109 calls to 39–47 calls, a 57–59%
reduction. Deferring implicit operands applied to 1,191–1,304
instructions per timed request. The counter estimates that those
instructions avoid moving 5,237–5,943 implicit operands during
explicit operand insertion. The register-map counter records final
table capacity in bytes summed over all blocks.

Timing used BOLT 19.1.1 and separate training profiles for the two
probe builds. Each mode was compared to its own control in the same
executable. The tests used 28 paired generation rounds and 16 separate
instruction-creation timer rounds per request. Negative values mean
less CPU time.

Combining the first four changes reduced instruction-creation time in all
four cases. Reserving the register map reduced emission time but increased
the final table capacity.

The confirmation sweep used 40 generation pairs and 24 instruction-creation
timer pairs per request. The full combination reduced generation time in
three cases and increased it for K1 with LTO off. The per-block cache also
had mixed whole-command results. Both changes remain bench probes.

On revision `1590fcecabd`, the standard `gfx90a-host-bolt` target
passed. The probes passed 216 initial assembly comparisons across
the two sweeps and 104 BOLT checks of assembly, assembled ELF, linked
HSACO and repeatability. Each sweep covered K0 prefetch 0, 1 and 2
and K1 with device LTO on and off. The matched assembly hashes are
in the parity table. An additional 54 CPU comparisons covered
K0 on gfx942 and gfx950 and K1 on gfx950. The seven targeted CTest
checks passed in both builds, including linked CPU replay, prefetch
and wait-pass checks. Launch ABI and machine waits also matched stock
LLVM for modes 16, 48 and 63.
[Complete BOLT parity matrix](results/gfx90a-selectiondag-instruction-emission-20261216/bolt-parity.tsv)
[Cross-target parity checks](results/gfx90a-selectiondag-instruction-emission-20261216/cross-target-parity.tsv)

The first probe patch targets the pinned AMD LLVM source. Apply the
register-class patch on top to test modes 16 and 32. Both were built as
host object overlays and linked ahead of the SDK SelectionDAG archive.
`TL_EMIT_COUNTS=1` prints the operation counts.
[Emission probe patch](results/gfx90a-selectiondag-instruction-emission-20261216/emitter-probes.patch)
[Register-class probe patch](results/gfx90a-selectiondag-instruction-emission-20261216/register-class-probes.patch)
[Profile samples](results/gfx90a-selectiondag-instruction-emission-20261216/profile-samples.tsv)

### Local LLVM CPU batch on gfx90a

The standalone LLVM patch reduced CPU time for every measured gfx90a
generation request with BOLT. The patch visits only physical registers
written in the current block. Their definitions and uses still produce
the same assembly and linked code objects.

Median paired savings per generation request are shown below. The
combined build uses runtime probe controls. The standalone build uses
the clean LLVM patch. K0 uses wide staging with prefetch 2 here. The
parity matrices also cover K0 prefetch 0 and 1.

Each standalone BOLT executable uses the profile from its own source
variant, trained with K0 prefetch 1 and K1 and device LTO off. The
instrumented LTO-on builds crashed during profile collection, so the
same variant-specific profiles were used for the LTO-on optimization.
A repeat using a shared probe profile also reduced CPU time for every request.

[All paired timing summaries](results/gfx90a-llvm-cpu-batch-20261216/timing-summary.tsv)

Runs used a Ryzen AI 7 PRO 350, host Clang 20.1.2, BOLT 19.1.1
and the ROCm 7.2.4 SDK at the LLVM revision listed above. Whole
generation figures use child CPU time. LLVM pass figures come from a
separate run with `-time-passes`. Modes run in randomized order within
each round, after three warm-up rounds, and each timed output is
compared with its stock assembly. LTO refers to device helper bitcode
linking. BOLT optimizes the host generator executable.

**Scheduling and emission together.** The combined mode reduced total CPU time in this sweep. Both scheduling
and instruction creation improved. All 32 output
comparisons passed across both LTO settings and four modes.

[Parity matrix](results/gfx90a-llvm-cpu-batch-20261216/combined-verify.tsv)

**Physical-register liveness.** LLVM's `LiveVariables` pass scans
all supported register slots at each block exit and resets both
register arrays between blocks. Tracking the slots written in a block
lets it keep the same ascending scan order while visiting 323–405
slots per request instead of 4.06–4.51 million. The distinct controls
test a sparse end scan (1), sparse reset (2), distance-map entries only
for physical-register instructions (4), and a sparse register-mask scan
(8). Add the values to combine them. The timed kernels exercised no
register-mask scans. All 16 modes passed the 128-case assembly screen.
The seven timed modes also passed 56 comparisons of complete assembly,
assembled ELF, linked HSACO and a second generation. Using the sparse
end scan and reset together reduced CPU time for the complete
generation request by paired median. This is the combination in the
standalone patch. The patch keeps the stock register-mask scan.
The probe control evaluates the mode and counter checks during its
full register scan. The separate executable removes those checks
and is the baseline for reporting standalone patch savings.

The seven existing CPU integration tests for gfx90a linked replay,
wait-pass parity, prefetch variants, and kernel generation passed with
LTO on and off.
[Pinned LiveVariables source](https://github.com/RadeonOpenCompute/llvm-project/blob/f58b06dce1f9c15707c5f808fd002e18c2accf7e/llvm/lib/CodeGen/LiveVariables.cpp)
[Operation counts](results/gfx90a-llvm-cpu-batch-20261216/live-counts.tsv)

[Parity matrix](results/gfx90a-llvm-cpu-batch-20261216/live-verify.tsv)
[Liveness probe patch](results/gfx90a-llvm-cpu-batch-20261216/liveness-probes.patch)
[Standalone sparse liveness patch](results/gfx90a-llvm-cpu-batch-20261216/sparse-liveness.patch)

The baseline samples located 965 of 1,280 liveness samples in the
end-of-block scan. The samples came from the BOLT control, using 80 fresh processes per request and periodic CPU sampling. Of
1,515 samples taken during interval joining, 283 landed inside
`LiveIntervals::extendSegmentsToUses`. Another 76 landed in
`SmallPtrSetImplBase::insert_imp_big` while that phase was active.
[Phase samples by symbol](results/gfx90a-llvm-cpu-batch-20261216/phase-samples.tsv)

**Live-range lookups.** The second register-analysis build tested the same
result as LLVM's binary lookup with a linear scan for at most four
segments, or early exits before the first segment ends and past the last
segment. It also tested the short scan together with sparse liveness.
The lookup deltas changed sign by request, and the middle half of
measurements crossed zero in every case. The sparse mode's savings
stayed roughly the same with the short scan enabled.

All 40 gfx90a comparisons passed. The selected probes also matched
stock assembly, assembled ELF and linked HSACO for K0 on gfx942 and
gfx950 and K1 on gfx950 in 30 additional CPU comparisons.
[Range probe patch](results/gfx90a-llvm-cpu-batch-20261216/live-range-probes.patch)

[Parity matrix](results/gfx90a-llvm-cpu-batch-20261216/range-verify.tsv)
[Cross-target parity](results/gfx90a-llvm-cpu-batch-20261216/cross-target.tsv)

**Interval joining.** Two probes replaced the set of visited predecessor
blocks with a bit vector keyed by block number, or cached the last
block for slot indexes without a machine instruction.
Modes 1 and 2 enable the respective probes and mode 3 combines them.
The cache found zero reusable lookups in these requests. All 32 gfx90a
comparisons passed. Apply this probe after `liveness-probes.patch` to
retain the interval-joining sample markers.
[Operation counts](results/gfx90a-llvm-cpu-batch-20261216/coalesce-counts.tsv)
[Probe patch](results/gfx90a-llvm-cpu-batch-20261216/coalescer-probes.patch)

[Parity matrix](results/gfx90a-llvm-cpu-batch-20261216/coalesce-verify.tsv)

The standalone predecessor bit vector reduced coalescer and total CPU
time by paired median without BOLT.
Both builds already include sparse liveness. The middle half of the
generation deltas crossed zero in three of four cases. The pass
timing is the clearer signal. This patch passed the coalescing
verifier and complete stock parity on gfx90a. It also matched
the eight gfx942 and gfx950 comparisons, including the 16x16 control.
[Standalone predecessor patch](results/gfx90a-llvm-cpu-batch-20261216/sparse-interval-predecessors.patch)

[Standalone gfx90a parity](results/gfx90a-llvm-cpu-batch-20261216/clean-interval-verify.tsv)
[Standalone cross-target parity](results/gfx90a-llvm-cpu-batch-20261216/interval-cross-target.tsv)

**Combined scheduling, emission and liveness.** The optimized
scheduling and emission paths ran alongside sparse liveness in
the same executable. Savings persisted with every output identical
to the stock assembly, ELF and HSACO across 32 full comparisons.
The middle half of paired changes showed savings in all four timed cases.

[Parity matrix](results/gfx90a-llvm-cpu-batch-20261216/cumulative-verify.tsv)

**Checking the standalone patch.** The standalone build also passed
LLVM's `-verify-machineinstrs`. We compared its machine IR with the
control immediately after `livevars`, where LLVM records the kill and
dead flags this change could affect. The 16 dumps matched byte for
byte and `-verify-coalescing` passed on the same requests. The matrix
covers both device LTO settings, gfx90a K0 at all three prefetch values
and K1, gfx942 K0, and gfx950 K0, K1 and the 16x16 control.
[Machine IR checks](results/gfx90a-llvm-cpu-batch-20261216/machine-ir.tsv)
[Standalone cross-target parity](results/gfx90a-llvm-cpu-batch-20261216/clean-cross-target.tsv)

**Replaying the standalone patch.** Apply only `sparse-liveness.patch`
from the batch to a ROCm LLVM checkout at
`f58b06dce1f9c15707c5f808fd002e18c2accf7e`. The patch applies to
`llvm/lib/CodeGen/LiveVariables.cpp` and its private helper declarations
in `llvm/include/llvm/CodeGen/LiveVariables.h`. Rebuild `LLVMCodeGen`
with the SDK's release settings and link a separate copy of the
TensileLite generator against that library. Keep an otherwise
identical stock build. The local run compiled and linked just the
replacement object ahead of the unchanged SDK archives. Compare the
entire emitted files with `cmp`, assemble both using the pinned
`llvm-mc` for the request's target, and link them with
`ld.lld -shared --no-undefined`. Compare the objects and linked images
with `cmp` as well. The liveness probe patch uses the same file
and should be applied to a separate copy of the pinned source.

### Both register-analysis patches in one BOLT build

Together, the two standalone patches reduced median gfx90a generation
CPU time with BOLT enabled and disabled. The control
recompiled the two original LLVM translation units with the same host
flags. Each candidate used its own BOLT profile from K0 prefetch 1 and
K1 with device LTO off, then applied that profile to both LTO builds.

The figures are paired median savings over 60 rounds per case.
The 24 pass-timed rounds attributed most of the combined BOLT savings to
liveness analysis, with smaller gains in register coalescing. All
48 gfx90a checks matched stock assembly, ELF and linked HSACO, including
a second generation and LLVM's machine verifier. A separate matrix of
48 checks covered gfx942 K0 and gfx950 K0, K1 and the 16x16 control.

The stock BOLT profile had 984 samples in `LiveVariables::runOnBlock`,
compared with 45 in the combined build in 400 whole-program profiling
runs per build. Known-bit calculations, register aliases, and
super-register-class matching account for more of the remaining
samples.
[Paired CPU and pass timings](results/gfx90a-llvm-register-followup-20261216/summary.tsv)
[gfx90a BOLT parity](results/gfx90a-llvm-register-followup-20261216/clean-fresh-bolt-verify.tsv)
[gfx942 and gfx950 parity](results/gfx90a-llvm-register-followup-20261216/reg-cross-target.tsv)
[Stock CPU symbols](results/gfx90a-llvm-register-followup-20261216/stock-whole-samples.tsv)
[Patched CPU symbols](results/gfx90a-llvm-register-followup-20261216/patched-whole-samples.tsv)

**Building all three register-analysis variants with CMake.** Use the
same two wide-staging BOLT builds described above. Set
`TL_LLVM_REGISTER_SOURCE` in both to the checked-out or exported ROCm
LLVM source tree at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.

```sh
for build in "$build_off" "$build_on"; do
  cmake -B "$build" -DTL_LLVM_REGISTER_SOURCE="$llvm_source"
  cmake --build "$build" --target llvm-register-analysis-overlays
done
```

The build copies and verifies three LLVM source files and applies the
two standalone patches inside the build directory. The
`generator-llvm-register-stock` control recompiles both stock
translation units with the same flags as the two candidates.
`generator-llvm-register-liveness` changes only physical-register
liveness. `generator-llvm-register-both` also uses the predecessor bit
vector. All three retain the wait adapter command line. These link-time
overlays are for local measurements against the pinned static SDK.
The liveness patch changes private LLVM declarations, so releasing it
as part of an LLVM backend requires rebuilding the SDK with the patch.

Run the complete comparison from the LTO-on build directory.

```sh
cmake --build "$build_on" --target gfx90a-register-analysis
```

The target builds both LTO configurations and checks K0 prefetch 0, 1
and 2 and K1 against the independent stock generator. It trains each
overlay separately with device LTO off, checks the resulting BOLT builds,
then measures all three variants in randomized order within each paired
round. The output directory printed by the target contains
`register-timings.tsv` with the CPU milliseconds for all variants, with
and without BOLT. `TL_BOLT_BENCHMARK_ROUNDS` sets the number of rounds.
The timing phase pins every sample to the lowest CPU in the caller’s
affinity mask and prints its CPU number. Use `taskset -c <cpu>` to
choose a different CPU. This keeps each pair on the same core on hosts
that expose cores with different performance.

The eight-round CMake check passed all 48 assembly, ELF and linked
code-object comparisons, including repeat generation. It recorded 128
timing rows covering both LTO settings and both BOLT settings.
[Parity](results/gfx90a-llvm-register-followup-20261216/cmake-register-parity.tsv)

**Adding the register-table patches.** Set `TL_LLVM_REGISTER_TABLES=ON`
in both builds to include a fourth variant. The stock control,
liveness-only variant, and liveness-plus-intervals variant all
recompile the original register-table sources.
The combined executable links the liveness and interval changes plus
the local alias mask and cached superclass composition. Every variant
uses the same final wait adapter.

```sh
for build in "$build_off" "$build_on"; do
  cmake -B "$build" -DTL_LLVM_REGISTER_SOURCE="$llvm_source" \
    -DTL_LLVM_REGISTER_TABLES=ON
done
cmake -B "$build_on" -DTL_BOLT_BENCHMARK_ROUNDS=32
cmake --build "$build_on" --target gfx90a-register-analysis
```

The 32-round comparison checked the combined variant and all three
controls against stock LLVM. [Combined register patches with the final wait adapter](results/gfx90a-llvm-combined-registers-20261216/README.md)
The follow-up isolates the K0 prefetch 0 slowdown and reruns the matrix on
one timing core. [Prefetch 0 diagnosis and pinned rerun](results/gfx90a-k0-prefetch0-timing-20261216/README.md)

**Adding the sparse alias comparison.** Enable
`TL_LLVM_SPARSE_ALIASES=ON` with `TL_LLVM_REGISTER_TABLES=ON` in both
device LTO builds. The CMake target adds `sparse-aliases` alongside
`combined`. It applies one additional patch to the alias implementation
and links the same liveness, intervals, register-class and wait code.

```sh
for build in "$build_off" "$build_on"; do
  cmake -B "$build" -DTL_LLVM_SPARSE_ALIASES=ON
done
timing_cpu=2
taskset -c "$timing_cpu" cmake --build "$build_on" --target gfx90a-register-analysis
```

[Source patch, timings and parity](results/gfx90a-sparse-aliases-20261216/README.md)

The five-variant target captures stock assembly twice per request and
device-LTO build to prove that the reference is repeatable. It assembles
and links one stock copy, then compares every candidate with those
bytes. The candidate wait audit, ABI check, assembly repeat and
independent ELF and HSACO checks still run per variant. The warm verification phase took 9.1% less time on CPU 3 and 5.6% less
on CPU 1. Each before-and-after run
reused the five BOLT artifact sets.
[Full parity](results/gfx90a-bolt-cache-20261216/verification-reuse-parity.tsv)
[First-byte diagnostics](results/gfx90a-bolt-cache-20261216/verification-reuse-mutations.tsv)

Additional results cover [sparse liveness with stock LLVM headers](results/llvm-header-stable-liveness-20261216/README.md),
[physical register dependencies in the machine scheduler](results/llvm-machine-scheduler-20261216/README.md),
[live-range searches](results/llvm-live-range-search-20261216/README.md),
and [gfx90a wait planning](results/gfx90a-wait-planning-20261216/README.md).

### Profiling live-range lookups after BOLT

Live intervals, live ranges and coalescing accounted for 7.3% of the
sampled CPU time in the combined register build. The opt-in
`TL_LLVM_REBUILD_LIVE_INTERVAL` variant recompiles the pinned LLVM
translation unit with the host flags used for the other overlays.
[Profile, timings, parity and build instructions](results/gfx90a-live-interval-rebuild-20261217/README.md)

### Rebuilding LLVM ValueTracking

`TL_LLVM_REBUILD_VALUE_TRACKING` adds the pinned LLVM
`ValueTracking.cpp` on top of the `TL_LLVM_REBUILD_LIVE_INTERVAL`
comparison. [Timing results, parity and build instructions](results/gfx90a-value-tracking-rebuild-20261217/README.md)

### Live-range worklist searches

Reusing the existing segment search removed 32,012–58,816 searches per
gfx90a generation. BOLT timing intervals included zero in all eight
cases. The block lookup cache had zero hits. Both experiments preserved
register-coalescing output and final code bytes across gfx90a, gfx942
and gfx950. [Results and patches](results/gfx90a-live-range-worklists-20261216/README.md)

The later [predecessor live-out cache](results/gfx90a-llvm-liveout-cache-20261216/README.md)
shortened register coalescing but gave mixed full-generation BOLT results.
[MachineCSE lookup reuse](results/gfx90a-llvm-machine-cse-20261216/README.md)
removed repeated lookups with no clear BOLT gain.

### Register aliases and common super-register classes

LLVM looked up roughly 15,000 register alias lists per gfx90a request.
About 750 were new. The cache builder visited approximately twice as
many aliases as it kept because its iterator can return the same
register through multiple subregister paths. Marking each alias as it
is collected and keeping the resulting vector capacity reduced CPU time by paired median in the BOLT probe. The middle half of
the timing deltas crossed zero in all four cases. The combined mode
uses a per-thread marking array and about 6,000 additional 16-bit
capacity slots per tested request.

Checking whether the subregister indices compose to the same value
before intersecting register-class masks removed 96.1–96.7% of mask
intersections. Coalescer median CPU time fell, while the generation changes varied by kernel. These probes motivate
the separately linked clean trials.

All twelve modes passed 96 gfx90a comparisons of repeatable assembly,
assembled ELF and linked HSACO. A direct LLVM test also compared every
alias list and 18,000 sampled superclass queries on gfx90a, gfx942,
gfx950 and x86-64. Register ordering, the alias lists' self entries,
the selected classes and both subregister outputs matched stock LLVM.

[Operation counts](results/gfx90a-llvm-register-queries-20261216/register-query-counts.tsv)
[gfx90a parity](results/gfx90a-llvm-register-queries-20261216/register-query-verify.tsv)
[Direct register-query parity](results/gfx90a-llvm-register-queries-20261216/register-query-exhaustive.tsv)
[Register-query test driver](results/gfx90a-llvm-register-queries-20261216/register-mir-check.cpp)
[Alias probe](results/gfx90a-llvm-register-queries-20261216/MCRegisterInfo-probes.patch)
[Superclass probe](results/gfx90a-llvm-register-queries-20261216/TargetRegisterInfo-probes.patch)

### Reading the LLVM launch ABI from assembly

Starting ABI field lookups at the kernel descriptor reduced CPU time in
that step for gfx90a K0 and K1. Whole-generator changes went in both
directions.
The probe used 48 interleaved rounds per request and device LTO setting.

The generator now searches for the descriptor once and reads the
resource fields and metadata from there. Assembly without the descriptor
marker is searched from the beginning. The final build matched stock
assembly, ELF and linked code objects across 17 checks, including a
second generation on each request. The matrix includes gfx90a, gfx942,
gfx950 and gfx1100. All 12 LLVM CTests passed in each LTO build.

[Final parity matrix](results/llvm-abi-scan-20261216/parity.tsv)

### Known-bit calculation in the LLVM IR optimizer

The branch-context follow-up compared three ways to reduce dominance
or constant-pattern queries. The BOLT results varied by request. The direct LLVM test matched stock
known-bit masks for 2,034 value and use-block pairs.
[Branch-context results](results/gfx90a-knownbits-context-20261216/README.md)

Combining two small changes to `ValueTracking` reduced paired median CPU
generation time in separately trained BOLT executables. Without BOLT,
the results went in both directions. The measurements include code layout
differences between the separately linked executables.

One change constructs the secondary bit mask in the operator cases
that use it. The other skips the context query when the caller has
supplied neither injected conditions nor the analyses needed to refine
the result. The counters found no operators wider than 64 bits in K0
and K1. They also showed that 5,770–7,282 context queries per timed
request had no applicable context.

All 64 gfx90a checks matched stock assembly, ELF and linked code
objects, with a second generation in both LTO configurations. The
64 optimized IR comparisons covered gfx90a and gfx950. A separate
known-bits test compared 500 IR values, up to seven query contexts per
value and integer widths up to 256 bits. A follow-up in one executable
per LTO setting showed mixed optimizer timings without BOLT. The
separately linked BOLT figures capture the full build effect, including
layout, so the known-bits changes remain experimental.

[Optimized IR parity](results/gfx90a-llvm-knownbits-20261216/value-ir.tsv)
[Combined patch](results/gfx90a-llvm-knownbits-20261216/both.patch)
[Shared-executable comparison](results/gfx90a-llvm-knownbits-20261216/shared-executable.md)

### Verified gfx90a CPU generation results

The final wait adapter reduced median CPU generation time across all eight
paired comparisons with stock LLVM when using host BOLT. All eight gfx90a cases passed full assembly,
ELF, HSACO, and launch ABI checks with device LTO on and off. The
comparison covers K0 prefetch 0, 1 and 2 and K1. [Stock LLVM comparison](results/gfx90a-wait-stock-llvm-20261216/README.md)

[Remaining CPU hotspots](results/gfx90a-after-wait-profile-20261216/README.md)
[Opcode lookup experiment](results/gfx90a-amdgpu-opcode-lookup-20261216/README.md)
[Register-class filtering experiment](results/gfx90a-minimal-register-class-20261216/README.md)

## Run K0 on gfx942 or gfx950

Use a container with a ROCm LLVM development SDK to build the images. Run
them in a container with HIP and an installed hipBLASLt catalog for the
same GPU target. The run checks the device against the manifest before
loading the code objects. The same analyzer reads results for all three
targets.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
target=gfx942                       # or gfx950
run_dir=/out/k0-$target              # writable output mounted in both containers
rocm="${ROCM_PATH:-/opt/rocm}"
llvm_bin="${LLVM_BIN:-$rocm/lib/llvm/bin}"
python3 -B "$bench/gfx90a.py" build --target "$target" --rocm "$rocm" \
  --llvm-bin "$llvm_bin" --jobs 2 --output "$run_dir/images" \
  --staging scalar --prefetch 2 --lto on --lto off
python3 -B "$bench/gfx90a.py" run --rocm "$rocm" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/timing" \
  --time-hipblaslt --batch-timing --warmups 10 --rounds 31 \
  --case aligned --case short-k --case k-tail --case large
python3 -B "$bench/analyze-gfx90a-k0.py" --manifest "$run_dir/images/manifest.json" \
  --run-dir "$run_dir/timing" --by-context
```

The example checks all 15 workloads for correctness before timing the four
selected cases. The `device_us` and `launch_and_sync_us` values already
report time per launch. `launches_per_sample` records how many launches
contributed to each sample. The early-publication, alternating-load, and
experimental machine-scheduler comparisons apply to gfx90a.

## Try the gfx1100 wave32 K0 prototype

The experimental gfx1100 path uses four 32-lane wavefronts per K0 tile and
emits an FP16 wave matrix multiply-accumulate (WMMA) instruction with FP32
accumulation. It shares K0 argument routing and output handling with the
CDNA path. Start with scalar loads, prefetch 0, and device LTO off.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
run_dir=/out/k0-gfx1100
python3 -B "$bench/gfx90a.py" build --target gfx1100 \
  --rocm "${ROCM_PATH:-/opt/rocm}" --llvm-bin "$LLVM_BIN" --jobs 2 \
  --output "$run_dir/images" --staging scalar --prefetch 0 --lto off
```

The build checks the linked gfx1100 ELF target, wave32 descriptor, and
128-thread launch metadata. Archives of `dba4438f9f6` and `66a491d8512`
built in the pinned ROCm 7.2.4 LLVM 22 container both reproduced the
linked object staged on Alola, with SHA-256
`f03cc68cc465d03b77fbee268ee276ddcebe4a3b51876fdcd4fc8bf8079c9e18`.
Use the K0 `run` command above with this manifest on a gfx1100 GPU in a
container with a gfx1100 hipBLASLt catalog. With the HIP and hipBLASLt
development libraries installed, an image without the gfx1100 catalog
can still check all 15 workloads against CPU GEMM, including output
padding. This verification produces no timing samples. On MI300A,
Alola job `68896965` verified all 15 workloads with both this mode
and the default hipBLASLt comparison.

```sh
python3 -B "$bench/gfx90a.py" verify --cpu-only \
  --rocm "${ROCM_PATH:-/opt/rocm}" --manifest "$run_dir/images/manifest.json" \
  --output "$run_dir/cpu-verification"
```

The HIP runtime in the staged gfx950 image reported no device. On two
Markham workstation nodes, the ROCm 7.2.4 image reached `hsa_init`, which
returned `HSA_STATUS_ERROR_OUT_OF_RESOURCES`. On the second node,
Alola job `68891225` confirmed that the container could open `/dev/kfd`.
A follow-up on that node, job `68891468`, found that the ROCm runtime's
attempt to open `/dev/dri/renderD131` returned `EINVAL` during topology
discovery. A full four-GPU allocation on another Markham workstation
returned `EINVAL` for render node 128 in both the ROCm 7.2.4 image
(job `68896887`) and the staged TheRock 7.14 image (job `68896933`).
Job `68902428` allocated all three GPUs on the workstation from job
`68891225` and tried each assigned device with its own visibility mask.
ROCm 7.2.4 returned `HSA_STATUS_ERROR_OUT_OF_RESOURCES` for all three
attempts before K0 could launch.
GPU correctness and timing still require an allocation where ROCm can
initialize and report a gfx1100 agent.

### Check gfx1100 K0 with rocJitsu

rocJitsu 0.3.0 from `ROCm/rocm-systems` at
`e87e18890e8f55caf444e6d7051c2a9e33c67b49` executed the same linked object
using the functional `gfx1100_w7900.json` configuration. The runs used
the pinned ROCm 7.2.4 LLVM 22 container without GPU devices. The benchmark
from `b30f3491f6980bbf2239c54e87ee2ef97c403799` passed `one-tile` and
`few-tiles` against the CPU GEMM reference, including output padding.
A scratch copy of the runner with six compact workload definitions
added also passed on the same object.

| Workload | M × N × K | Batches |
| --- | --- | ---: |
| One tile | 32 × 32 × 32 | 1 |
| Few tiles | 64 × 96 × 64 | 1 |
| M edge | 33 × 32 × 32 | 1 |
| N edge | 32 × 33 × 32 | 1 |
| K tail | 32 × 32 × 33 | 1 |
| Batch stride | 33 × 35 × 33 | 2 |
| Odd leading dimensions and shifted operands | 33 × 35 × 33 | 1 |
| Beta 1 | 33 × 35 × 33 | 1 |

Inside the container, point `rocjitsu_bin` at the built simulator and
`rocjitsu_src` at the pinned `rocm-systems` checkout. Compile the
benchmark from the tested TensileLite revision, then run the two
existing workloads with zero timing rounds.

```sh
set -eu
rocm=${ROCM_PATH:-/opt/rocm}
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
images="$run_dir/images"
printf '%s  %s\n' f03cc68cc465d03b77fbee268ee276ddcebe4a3b51876fdcd4fc8bf8079c9e18 \
  "$images/scalar-p0-lto-off.hsaco" | sha256sum -c -
c++ -std=c++20 -O2 -D__HIP_PLATFORM_AMD__ -isystem "$rocm/include" \
  "$bench/k0-bench.cpp" -L"$rocm/lib" -L"$rocm/lib64" \
  -lhipblaslt -lamdhip64 -o "$run_dir/k0-bench"
symbol=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["symbol"])' \
  "$images/manifest.json")
for workload in one-tile few-tiles; do
  "$rocjitsu_bin" --config "$rocjitsu_src/emulation/rocjitsu/configs/gfx1100_w7900.json" \
    -- "$run_dir/k0-bench" --target gfx1100 --cpu-only 0 0 0 "$workload" \
    "$symbol" scalar "$images/scalar-p0-lto-off.hsaco"
done
```

Each run reports `verified` equal to 1 on an emulated AMD Radeon Pro
W7900. These eight functional checks produced no timing samples.

A build from `0f99d99496e` reproduced the same HSACO SHA-256. All 15
standard workloads passed the CPU GEMM and padding checks on that
image. To repeat the suite, use the names printed by `k0-bench --list`
in the loop above. The 4096³ workload hit the initial 180-second
process limit. It passed with an eight-CPU container, rocJitsu
`--cpu-thread-budget 9`, and a 42-minute process limit.

The runner from `2dd2e045fec` passed nine additional route fixtures on
the same object. These covered disjoint pointer-array allocations,
including a staggered launch, interleaved and coalesced split
workspaces with and without empty partitions, and the direct epilogue
with null unused operands and active beta. The split-workspace checks
compare partial sums and padding. Final split-K conversion is a
separate check using the original gfx90a converter.

The same rocJitsu revision's `rj_waitcheck --target gfx1100 --summary-only
--check-counter-parity` analyzed one kernel with 1,529 instructions and
74 modeled memory events. It reported zero wait diagnostics. All 28
wait fields matched the modeled requirements.

### Compare with the public gfx1100 hipBLASLt catalog

The public ROCm 7.2.4 Ubuntu 24.04 package supplies hipBLASLt 1.2.2,
revision `dabb6df2b9`, and its gfx1100 catalog. Use the matching
`librocroller.so.1` and keep `TensileLiteLibrary_lazy_Mapping.dat` with the
catalog so the runner can look up explicit algorithm indices.
[Download hipBLASLt 1.2.2 for ROCm 7.2.4](https://repo.radeon.com/rocm/apt/7.2.4/pool/main/h/hipblaslt/hipblaslt_1.2.2.70204-93~24.04_amd64.deb)

| Workload on the emulated W7900 | hipBLASLt algorithm | Macro tile | Evidence |
| --- | ---: | --- | --- |
| `one-tile` | 1144 | 16 × 64 | Heuristic result passed the CPU and LLVM K0 checks |
| `aligned`, `short-k`, `k-tail` | 1140 | 128 × 48 | Heuristic results passed the CPU and LLVM K0 checks |
| `large` | 1137 | 64 × 96 | First heuristic result, passed the CPU check with zero workspace |
| `large` | 1143 | 32 × 32 | Selected explicitly, passed the CPU check with zero workspace |

The public catalog supplied a heuristic solution for all 15 standard
workloads, and every selected solution passed CPU GEMM and padding checks
under rocJitsu. For `large`, a reference-only runner checked both
algorithms by index against the CPU result at 4096³.

Alola job `68890686` initialized a physical Radeon Pro W7800 and passed
the wave32 WMMA smoke test with 256 exact FP32 results. The K0 run stopped
at the installed hipBLASLt check for `one-tile`. Algorithm `1144` from
revision `dabb6df2b9` returned `12.999998` at output slot 0, where the CPU
reference expected `13.000000`. That check ran before the LLVM K0
comparison, and dependent timing job `68898993` was cancelled.

Alola job `68902163` checked the LLVM K0 object directly against CPU
GEMM on the W7800. The `scalar-p0-lto-off` image differed at the first
output of `one-tile`. The exact check stopped before the remaining
workloads. Slurm cancelled dependent timing job `68902273`.

W7800 diagnostic job `68919179` reproduced the exact comparison failure
at K=16, 32 and 48 on the same 32×32 output tile. In all three cases
every differing output rounded to the expected integer, and padding
matched exactly. The K=16 case uses one WMMA step, so the discrepancy
already appears before a second reduction step can contribute. The
exact check still gates gfx1100 timing.
Job `68919237` compared the original image with a diagnostic image that
stores the WMMA accumulator directly. Both had the same mismatch counts
and maximum absolute error at each K. The discrepancy is present before
epilogue arithmetic.

Standalone job `68919626` ran one wave32 WMMA on a Radeon Pro W7800
using the HIP compiler builtin and independent operand construction.
All-ones and lane-distinct single-product controls matched CPU GEMM
exactly. The signed operands from the K=16 K0 fixture differed at 144
of 256 outputs. Every difference rounded to the expected integer.
This reproduces the discrepancy without K0's operand loads, reduction
loop, or epilogue. The standalone probe reports the signed differences
and exits with failure if either exact control differs.

Build and run the probe inside a ROCm container with a gfx1100 GPU.

```sh
hipcc -O2 -std=c++17 --offload-arch=gfx1100 "$bench/gfx1100-wmma-probe.cpp" -o "$run_dir/gfx1100-wmma-probe"
"$run_dir/gfx1100-wmma-probe"
```
[Standalone WMMA probe](gfx1100-wmma-probe.cpp)

### Build and check the gfx1100 grouped K1 kernel

K1 uses one 32-lane wave per 16 × 16 tile. The same grouped K1 builders
read the packed and external launch records and store the results. The
gfx1100 target uses FP16 WMMA16 with FP32 accumulation, scalar operand
loads, prefetch 0, and no LDS or device LTO. Its launch arguments use the
same 144-byte layout as the original K1 kernel.

With `generator` pointing to `generator-llvm-ordinary` from a build with
`TL_ENABLE_LLVM_LDS_PILOT=ON` and `TL_ENABLE_LLVM_LTO=OFF`, run the
linked ABI check from a CPU host. Then use the same command with
`--cpu-only` in place of `--build-only` and a fresh output directory to
compare both grouped launch routes with CPU GEMM on a gfx1100 GPU.

```sh
python3 -B "$bench/gfx90a-k1.py" --target gfx1100 --prefetch 0 \
  --generator "$generator" --rocm "${ROCM_PATH:-/opt/rocm}" \
  --llvm-bin "$LLVM_BIN" --output "$run_dir/k1-build" --build-only
```

The `llvm-k0-gfx1100-kernel` and `llvm-k1-gfx1100-kernel` CTests also
check that the assembly and object files repeat byte for byte and that
the generator rejects prefetch 1. Use `k1-build-matrix.py --target gfx1100`
to package backend optimization levels 1 and 2 for a device comparison.

For functional replay on the CPU, pass `k1.hsaco` and the symbol from
`k1-build/verification.json` to the existing rocJitsu runner with the
`gfx1100_w7900.json` configuration.

```sh
symbol=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["symbol"])' \
  "$run_dir/k1-build/verification.json")
"$rocjitsu_build/gfx1250_gemm_replay" "$rocjitsu_src/configs/gfx1100_w7900.json" \
  "$run_dir/k1-build/k1.hsaco" "$symbol" --gfx1100-k1-bundle-fixtures
```

The replay checks packed and external records, including a 129-record
launch, sparsely populated groups, and mixed epilogues. It also verifies
that shifting one A pointer or omitting one bias is detected in the
changed record. Device timing requires a physical gfx1100 run.

### Check alternate operand layouts on gfx1100

Use `--operand-layout a-free`, `b-k`, or `a-free-b-k` with `--emit-config
k0` or `--emit-config k1`. The option selects which axis is contiguous
in each input matrix. The scalar WMMA16 loader uses that axis to compute
addresses while the launch argument layout stays the same. The caller
must place the operands in the selected layout.

```sh
layout=a-free-b-k
kernel="$run_dir/k1-$layout"
"$generator" --emit-config k1 --target gfx1100 --output "$kernel.s" \
  --operand-layout "$layout"
"$LLVM_BIN/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1100 -filetype=obj \
  "$kernel.s" -o "$kernel.o"
"$LLVM_BIN/ld.lld" -shared --no-undefined "$kernel.o" -o "$kernel.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' "$kernel.s")
TL_ROCJITSU_CHECK_BUFFERS=1 "$rocjitsu_build/gfx1250_gemm_replay" \
  "$rocjitsu_src/configs/gfx1100_w7900.json" "$kernel.hsaco" "$symbol" \
  --k1-operand-layout gfx1100 "$layout"
```

For K0, generate `k0` and use `--k0-operand-layout gfx1100 128 32 32
"$layout"` for its 128-thread, 32 × 32 tile. The gfx1100 CTests assemble
each layout twice and check its arguments, dispatch metadata, and exact
repeatability. The functional replay checks both output values and padding
and detects accesses outside the mapped buffers.

## Change the K0 experiment settings

| Setting | Values |
| --- | --- |
| Operand staging | Scalar, both wide, A-only wide, B-only wide |
| Global read prefetch | 0, 1, or 2 blocks |
| Device lowering | Full LTO with a separate tile-count helper, or per-module optimization with the helper in the module |
| AMDGPU backend optimization | Level 2 by default, level 1 for comparison. LLVM IR optimization stays at level 2. |
| LLVM machine scheduler | LLVM's default, `max-ilp`, or `iterative-minreg` for gfx90a K0 |

`build --matrix` with no staging or backend selection generates 12 scalar and
both-wide combinations. Select all four staging modes to generate 24 images,
or add both backend levels for the full 48. Use repeatable `--staging`,
`--prefetch`, `--lto`, and `--backend-opt` to build a smaller set. Omit
`--matrix` when choosing individual prefetch or LTO values. A plain `build`
generates the scalar and both-wide pair with two-block prefetch, full device
LTO and backend level 2. Each build checks the linked target, exports and
argument layout.

Timing prefers the scalar image with prefetch 2, full device LTO and backend
level 2 when that image is available. Use `--baseline PROFILE` to choose a
different generated baseline listed in the manifest. Add `--case one-tile
--case aligned --case odd-a-stride --case k-tail` to limit the timed workloads.
K0 correctness still covers all 15 workloads before timing.

### Compare LLVM machine schedulers

Use repeatable `--scheduler` options to generate alternative schedules with
the same generator binary for each staging and device LTO combination. The
build labels the images and records the scheduler in the manifest. The
analyzer holds the other settings fixed when comparing schedulers.

```sh
python3 -B "$bench/gfx90a.py" build --rocm "$rocm" --compiler "$host_cxx" \
  --output "$run_dir/schedulers" --jobs 2 --lto on --lto off \
  --scheduler default --scheduler max-ilp --scheduler iterative-minreg
python3 -B "$bench/gfx90a.py" run "${gpu_args[@]}" \
  --manifest "$run_dir/schedulers/manifest.json" --output "$run_dir/scheduler-timing" \
  --batch-timing --time-hipblaslt --warmups 10 --rounds 31 \
  --case one-tile --case aligned --case odd-a-stride --case k-tail
```

`max-ilp` asks LLVM to favor instruction-level parallelism.
`iterative-minreg` asks it to reduce register pressure. Both use LLVM's
existing per-function scheduler selection and are opt-in for gfx90a K0.
The C++ `compilation_pipeline` also exposes the target-machine factory,
module preparation, and optimization and assembly emission as replaceable
stages. The default pipeline uses LLVM for both device LTO and per-module
builds. A Stinky IR experiment would need to define which information crosses
one of these boundaries. Running StinkyTofu on the emitted gfx90a assembly
would first require target support for its instructions and scheduling
hazards.

The first scheduler comparison built 12 profiles using scalar and wide
staging, device LTO on and off, and all three schedulers. It used LLVM 22 to
build the images and TheRock ROCm 10.2 to run them on gfx90a. All 12 profiles
passed all 15 correctness workloads. A 31-round run timed all 15 workloads,
and a 101-round repeat timed four representative workloads.

| Workload | Fastest generated profile in the repeat | Paired time change vs. installed hipBLASLt |
| --- | --- | ---: |
| One tile | Wide, LTO on, default | +0.6% |
| Aligned | Wide, LTO off, `max-ilp` | +12.7% |
| Odd A stride | Wide, LTO off, `max-ilp` | +55.8% |
| K-tail | Wide, LTO off, `max-ilp` | +64.4% |

Although `max-ilp` had the lowest generated median on the three longer
workloads, the comparison with the matching default scheduler overlapped
the same-image noise in all three cases. The aligned wide LTO profiles
used 68 vector registers under all three schedulers. These measurements
favor testing a specific load and wait placement change over switching
the default LLVM scheduler.

### Compare early loads and partial waits

The early-publication variant applies to the both-wide gfx90a K0 path at
prefetch 2. In the prologue, LLVM issues two wide reads for the first tile
and two for the next tile before writing the first tile to LDS. AMDGPU
lowers those dependencies to `vmcnt(3)` and `vmcnt(2)`. In the steady loop,
the younger loads can stay in flight across publication of the carried tile
and the current tile's MFMA. The loop header still waits for the carried
registers. The scalar fallback still uses the original schedule.

From the repository root, build the early candidate, its matched prefetch-2
control, and the prior prefetch-1 reference. The run checks all 15 correctness
workloads against installed hipBLASLt and CPU GEMM before timing. Aligned and
large exercise the wide path. Odd strides and K-tail exercise fallback.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
host_cxx="${CXX:-/usr/bin/clang++-20}"
device="${HIP_DEVICE:-0}"
run_dir=$(mktemp -d "$HOME/k0-load-wait.XXXXXX")
python3 -B "$bench/gfx90a.py" build --rocm "$rocm" --compiler "$host_cxx" \
  --llvm-bin "${LLVM_BIN:-$rocm/lib/llvm/bin}" --output "$run_dir/images" \
  --staging wide --prefetch 1 --prefetch 2 --lto on --lto off --compare-early-publish &&
python3 -B "$bench/gfx90a.py" run --rocm "$rocm" --compiler "$host_cxx" --device "$device" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/timing" \
  --baseline wide-p2-lto-on --time-hipblaslt --batch-timing --warmups 10 --rounds 101
```

Use the analyzer with `--by-context` to compare early and default publication
at the same LTO setting. Compare those changes with the repeated-image
variation and the paired time against hipBLASLt.

Add `--compare-alternating` to the build command to compare a second candidate.
It alternates two copies of the early loop body so LLVM can keep each tile's
load registers live into the next phase. The comparison then includes eight
images. The assembly check requires partial waits after the younger loads
in the steady loop, in addition to the prologue. The GPU runner applies the
same correctness gate to every image.

## Compare wide loads on K tails

For aligned operands and full M/N tiles, the default K0 kernel uses scalar
loads for the entire reduction if K is not a multiple of 32. The opt-in
candidate uses wide loads for every complete block and bounds-checked scalar
loads for the remainder. The `k-tail` case has K=1025, so the candidate can
use wide loads for 32 of its 33 blocks. The candidate uses prefetch 1 so it
can be compared with the same loop schedule, with device LTO on and off.

From the repository root, use the same pinned toolchain as the other gfx90a
experiments. The run verifies all 15 workloads against installed hipBLASLt and
CPU GEMM before collecting timings for the four selected workloads.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
host_cxx="${CXX:-/usr/bin/clang++-20}"
device="${HIP_DEVICE:-0}"
run_dir=$(mktemp -d "$HOME/k0-wide-k-tail.XXXXXX")
python3 -B "$bench/gfx90a.py" build --rocm "$rocm" --compiler "$host_cxx" \
  --llvm-bin "${LLVM_BIN:-$rocm/lib/llvm/bin}" --output "$run_dir/images" \
  --staging wide --prefetch 1 --lto on --lto off --compare-wide-k-tail &&
python3 -B "$bench/gfx90a.py" run --rocm "$rocm" --compiler "$host_cxx" --device "$device" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/timing" \
  --baseline wide-p1-lto-on --time-hipblaslt --batch-timing --warmups 10 --rounds 101 \
  --case k-tail --case aligned --case large --case short-k
```

Run the paired analysis to compare `k_tail default->wide-blocks` at each
LTO setting. Use the K-tail result to measure improvement and the other
three workloads to check for overhead from the extra branch.

```sh
python3 -B "$bench/analyze-gfx90a-k0.py" --manifest "$run_dir/images/manifest.json" \
  --run-dir "$run_dir/timing" --by-context
```

CPU replay checks GEMM output and counts the wide reads for both strided and
pointer-array batches at selected K values from 1 to 1025. It covers cases on
either side of block boundaries and a separate split-K workspace case.
All four images preserve the launch ABI. The emitted kernel metadata reports
64 VGPRs, 4 AGPRs and zero scratch for all four. The control uses 82 SGPRs and
the candidate uses 87 with LTO off or 88 with LTO on. Hardware timing is pending.

## What the correctness checks cover

K1 runs three grouped GEMM problems in one launch. The runner compares both
LLVM argument routes, packed and external, with the installed hipBLASLt
grouped solution and an independent CPU GEMM.

For each K0 workload the runner requests the first heuristic solution from the
installed hipBLASLt library with a 128 MiB workspace limit. It calls
`hipblasLtMatmul` with the same FP16 inputs, FP32 outputs, leading dimensions,
batch strides, alpha and beta as the LLVM launches. A and B use transpose
descriptors so hipBLASLt reads the existing row-major buffers.
[hipBLASLt API](https://rocm.docs.amd.com/projects/hipBLASLt/en/docs-7.2.4/reference/api-reference.html)

The installed result has to match the independent CPU GEMM. Every built
variant then has to match the installed output exactly, including untouched padding.
The 15 workloads cover aligned tiles, edges, K tails, misaligned inputs,
strided batches, and active beta.

The K0 logs include one `.check.tsv` per workload with the installed library
version and revision, algorithm index, solution and kernel names, and
workspace. An output mismatch identifies the workload, output slot and
both values.

## Read the result

Published benchmark results report relative comparisons using named baselines.
Tables that compare medians use the stated reference median. Paired
percentages summarize changes between matched samples. Keep absolute timings,
throughput, and raw profiler exports in the private run directory.

Published JSON and TSV files contain the relative results and verification
metadata. Manifest digests in the receipts identify the original run manifests.
Use the original files when replaying an analysis that reads raw samples.

- **Correctness.** The timing run checks its outputs again after each workload.
  The results table appears after all timed checks pass. A failed comparison
  produces an error for that workload and a nonzero exit.
- **Timing.** The local runner shows elapsed GPU time and the median paired
  change for each profile relative to the baseline. A negative change
  means the profile took less time. The runner shuffles launch order and times
  the baseline image under a second label to measure noise. With
  `--time-hipblaslt`, HIP events bracket each full dispatch on the same stream
  for every profile. The runner checks that hipBLASLt selected the same
  solution during verification and timing. [HIP event timing](https://rocm.docs.amd.com/projects/HIP/en/docs-7.2.3/doxygen/html/group___execution.html)
- **Batched timing.** Add `--batch-timing` to measure back-to-back launches
  with one pair of stream events per sample. The runner doubles the batch
  size on the first generated profile until a sample reaches 1 ms or uses
  1,024 launches. Set `--launches-per-sample COUNT` with `--batch-timing`
  to use the same fixed count across repeat runs. All profiles use that count
  and reuse their input and output buffers. The TSV and JSON record
  `launches_per_sample`. Device and host
  times are reported per launch. This is useful for short workloads where
  single-launch measurements vary more.
- **Decision.** “Wide faster” or “wide slower” means the middle half of paired
  results cleared the same-image range and zero in that run. Repeat with a new
  output directory before choosing a default. “Inconclusive” means the
  measured separation was insufficient. Review aligned and fallback cases
  individually.

Each run saves `results.json` and a raw `.tsv` per workload. The JSON contains
the correctness failures, timing quartiles, same-image comparison, and device
and runtime info. With `--time-hipblaslt`, each result also records
`paired_change_vs_hipblaslt_percent` for the generated profiles. A positive
value means the generated profile took longer than the installed solution.
The runner checks every image hash before loading it.

## Capture a dispatch trace

Use `trace` to verify one workload under ROCprof. It requires `rocprofv3`
under the selected ROCm root. Use the two-image manifest from a plain
`build` for a focused trace.

```sh
python3 -B "$bench/gfx90a.py" trace "${gpu_args[@]}" \
  --manifest "$run_dir/images/manifest.json" \
  --output "$run_dir/trace-aligned" --case aligned
```

The output contains `verification.json` and ROCprof CSV and JSON under
`rocprof/`. The JSON associates each dispatch with its code object and its
register and LDS allocations. Collect performance numbers separately with
`run`. To inspect a compressed installed code object, use
`clang-offload-bundler --list` to find its gfx90a bundle, then unbundle it and
use `llvm-objdump -d` to inspect the full function across local labels.

## Initial gfx90a findings

An initial container run used two K0 images built from `61ff0c78143` with
ROCm 7.2.4 LLVM 22, then ran them with TheRock ROCm 10.2.
Both LLVM variants passed all 15 correctness workloads. With reused buffers
on one gfx90a device, installed hipBLASLt had a lower paired median time than
LLVM wide on all 15 workloads. In a 101-round repeat of four workloads, LLVM
wide took 12.5% longer on aligned, 59.0% longer on odd A stride, and 65.2%
longer on K-tail. These measurements precede the full variant matrix.

For the aligned workload, hipBLASLt selected algorithm `16093`. ROCprof
confirmed the dispatch and reported 32 vector registers for the installed
kernel and 68 for LLVM wide. Both used 12,672 bytes of LDS and zero
private-segment bytes. The installed loop
interleaves partial `vmcnt(7)` waits with LDS writes and next-trip loads.
The LLVM wide loop uses wider loads and includes full waits. The trace and
assembly identify memory overlap and register pressure as candidates for
follow-up measurements. Odd A stride and K-tail take the scalar staging
fallback in the two-image benchmark.

Use a separate variant for scheduling experiments so the current LLVM
images and installed hipBLASLt remain available as references. StinkyTofu's
gfx1250 work suggests checking next-trip load order and whether an
unreachable prologue path forced a full wait. LLVM's AMDGPU scheduling
groups and wait-count insertion pass are places to test those ideas on
gfx90a. [Next-trip load ordering](https://github.com/ROCm/rocm-libraries/pull/17101)
[Wait-count dataflow](https://github.com/ROCm/rocm-libraries/pull/16961)

## Compare settings and their interactions

Run the analyzer against a successful timing directory. It matches the raw
samples to the correctness records, then compares two settings from the same
round while holding the other settings fixed. It also reports how changing
two settings together affects time. The same-image samples show the variation
observed in that run.

Set `run_dir` to the directory printed by the full comparison.

```sh
run_dir=/path/to/tensilelite-gfx90a.XXXXXX
bench="$run_dir/src/projects/hipblaslt/tensilelite-codegen/bench"
python3 -B "$bench/analyze-gfx90a-k0.py" \
  --manifest "$run_dir/matrix/manifest.json" --run-dir "$run_dir/k0-timing" \
  --case aligned --sort effect --limit 12
```

Use the same manifest for the timing and analysis commands. Add
`--by-context` to see each combination of the held-constant settings, or use
`--format tsv` to export the comparisons.

## Full gfx90a matrix results

The December 15, 2026 run built and tested all 48 combinations of operand
staging, prefetch depth, device LTO, and backend optimization level at commit
`31a59b7cfec` with the default LLVM scheduler. The build and GPU run took
place in a container on one AMD Instinct MI210, using ROCm 7.2.4 LLVM 22
for generation and TheRock ROCm 10.2 for GPU execution. Every profile passed
all 15 correctness workloads. Timing used 10 warmup rounds, 101 measured
rounds, shared batch sizes, reused buffers, and the installed hipBLASLt
reference. [Timing table](results/gfx90a-k0-matrix-20261215.tsv)
[Run metadata and code object hashes](results/gfx90a-k0-matrix-20261215.json)

| Workload | Fastest generated profile | Paired time change vs. hipBLASLt |
| --- | --- | ---: |
| One tile | Wide, prefetch 0, LTO off, backend O1 | −3.0% |
| Few tiles | Wide, prefetch 1, LTO off, backend O2 | −5.9% |
| Aligned | Wide, prefetch 1, LTO off, backend O2 | +11.9% |
| Large | Wide, prefetch 1, LTO off, backend O2 | +7.6% vs. `MT32x32x32_MI16x16x1` (algorithm `16093`) |
| Odd A stride | Wide B, prefetch 1, LTO off, backend O2 | +14.3% |
| K-tail | Wide A, prefetch 1, LTO off, backend O2 | +57.4% |

For one tile, the middle half of paired changes crossed zero. For few tiles,
it ranged from −6.3% to −5.5% in the matrix run. In the early-publication and
alternating-load runs, the same wide prefetch-1 code object measured +2.56%
and +0.37% against hipBLASLt on few tiles. Those runs used 32 launches per
sample, compared with 16 in the matrix run. The other 13 matrix workloads
favored the installed solution. Prefetch 1 had the lowest generated median
on 14 workloads.
Staging only the aligned operand produced the lowest generated median on
both odd-stride workloads. These are results from one run on one GPU.

## gfx90a early-publication results

The December 15, 2026 run tested commit
`185f0c915010c29feed3bddca8c94fa2c508beaa` on one AMD Instinct MI210. The
container used AMD LLVM 22 from ROCm 7.2.4 for code generation and TheRock
ROCm 10.2 for GPU execution. The local image ID was
`sha256:bc94a841009052053136c81137ad229f2a386de9c695600c88b202060d640120`.
All six profiles passed all 15 workloads against both CPU GEMM and installed
hipBLASLt. Timing used 10 warmup rounds and 101 measured rounds with batched
GPU events. [Build and run options](#compare-early-loads-and-partial-waits)
[Build manifest](results/gfx90a-k0-early-publish-20261215/manifest.json)
[Correctness results](results/gfx90a-k0-early-publish-20261215/verification.json)

Change in median GPU time relative to installed hipBLASLt, with LTO enabled
for the generated profiles.
The hipBLASLt heuristic selected `MT32x32x32_MI16x16x1` (algorithm
`16093`) for `large`.

| Workload | Prefetch 1 vs hipBLASLt | Prefetch 2 vs hipBLASLt | Prefetch 2, early publication vs hipBLASLt |
| --- | ---: | ---: | ---: |
| Aligned | +13.23% | +12.02% | +11.53% |
| Large | +8.09% | +7.85% | +6.78% |
| Short K | +17.10% | +18.64% | +22.72% |
| K-tail | +56.68% | +66.22% | +65.17% |

In matched prefetch-2 comparisons, 26 of 30 early-publication results overlapped
the timing variation measured by running the same kernel image twice. Across
paired rounds, early publication reduced large-workload time by 1.02% with
LTO enabled and increased short-K time by 3.48% with LTO enabled and 2.72%
with LTO disabled. The K-tail case also cleared the measured variation with
a 1.59% increase with LTO disabled. [Paired analysis](results/gfx90a-k0-early-publish-20261215/analysis.tsv)

Installed hipBLASLt had a lower median GPU time than the LTO-on early variant
on all 15 workloads. With LTO off, the early variant had a lower median on
`few-tiles`, where the middle half of paired changes crossed zero.
[Timing results](results/gfx90a-k0-early-publish-20261215/results.json)

## gfx90a alternating-load results

The December 15, 2026 run tested commit
`af265644a079dc2ad9f2412d47ea0fdd1f6664ef` on one MI210, using the same
container as the early-publication run. Both new alternating-load profiles
and the six controls passed all 15 workloads against CPU GEMM and installed
hipBLASLt. The six control code objects matched the earlier build byte for byte.
 [Build manifest](results/gfx90a-k0-alternating-20261215/manifest.json)
[Correctness results](results/gfx90a-k0-alternating-20261215/verification.json)

Change in median GPU time relative to installed hipBLASLt across 101 measured rounds, with LTO on for LLVM.

| Workload | Prefetch 2 vs hipBLASLt | Early publication vs hipBLASLt | Alternating loads vs hipBLASLt |
| --- | ---: | ---: | ---: |
| Aligned | +12.82% | +12.93% | +10.22% |
| Large | +7.97% | +6.78% | +4.24% |
| Short K | +18.32% | +21.88% | +20.44% |
| K-tail | +66.42% | +65.33% | +65.02% |

On `large`, alternating loads reduced paired time relative to default
prefetch 2 by **3.44%** with LTO on and **3.25%** with LTO off. Both settings
improved on early publication by **2.37%**. The LTO-on alternating kernel
took **4.26% longer** than the installed hipBLASLt `MT32x32x32_MI16x16x1`
solution (algorithm `16093`, version code `100500`, revision `8faffed0f`).
On `short-k`, alternating loads increased time relative to default
prefetch 2 by **1.88%** with LTO on and **2.22%** with LTO off. Changes on
`k-tail` overlapped same-image timing variation. The paired median favored
installed hipBLASLt across all 15 workloads for both alternating profiles.
[Paired analysis](results/gfx90a-k0-alternating-20261215/analysis.tsv)
[Timing results](results/gfx90a-k0-alternating-20261215/results.json)

ROCprof traces on `large`, `short-k`, and `k-tail` confirmed that installed
hipBLASLt and all three LTO-on prefetch-2 variants launched 256-thread
workgroups with 12,672 bytes of LDS and zero scratch. The installed kernel
used 32 vector, 8 accumulator, and 96 scalar registers. The three LLVM
variants each used 68 vector, 20 accumulator, and 112 scalar registers.
The installed kernel used buffer loads and the generated kernels used
global loads. [Dispatch resources](results/gfx90a-k0-alternating-20261215/dispatch-summary.json)
[Installed code object](results/gfx90a-k0-alternating-20261215/hipblaslt-code-objects.json)

The MI210 runs measured paired changes on one GPU. They did not record
clocks or power state. Use these comparisons within the measured run.

## gfx942 hipBLASLt smoke test on Alola

Slurm job `68879297` compiled and ran an FP32 GEMM inside the
`hsl-bench_gfx942.sqsh` container on a Markham AMD Instinct MI300X. The
installed hipBLASLt library produced an exact CPU match for all 16,384
outputs of a 128 × 128 × 128 GEMM with neither input transposed. This
test exercised the container's installed gfx942 library. The LLVM K0
comparisons above used gfx90a. [Slurm result](results/gfx942-hipblaslt-smoke-68879297.log)

## gfx942 and gfx950 LLVM K0 results on Alola

Slurm jobs `68881399` and `68881412` ran on one Markham MI300X (gfx942)
and one MI355X (gfx950), respectively. The runs used the generator and runner
code in commit `a53a1345a7030ae4084d1eae05e0574aa12447f6`. The pinned
ROCm 7.2.4 LLVM 22 container built the code objects. Staged ROCm containers
compiled the benchmark and ran it against their installed hipBLASLt catalogs.
Both profiles on each GPU passed all 15 correctness workloads against
CPU GEMM and hipBLASLt. The four selected workloads used 10 warmup rounds
and 31 measured rounds.

Change in median GPU time per launch relative to the installed hipBLASLt solution. Positive values mean the generated kernel took longer.

| GPU target | Workload | Scalar, LTO off vs hipBLASLt | Other generated profile vs hipBLASLt |
| --- | --- | ---: | ---: |
| gfx942 | `aligned` | +73.37% | +72.59% |
| gfx942 | `short-k` | +33.28% | +36.45% |
| gfx942 | `k-tail` | +68.77% | +67.30% |
| gfx942 | `large` | +55.60% | +54.37% |
| gfx950 | `aligned` | +79.48% | +9.68% |
| gfx950 | `short-k` | +33.73% | +27.38% |
| gfx950 | `k-tail` | +74.28% | +72.98% |
| gfx950 | `large` | +61.81% | −11.90% |

The other gfx942 profile uses scalar staging with LTO on. Installed
hipBLASLt was faster than both profiles on all four timed workloads.
For `large` the heuristic selected `MT32x32x32_MI16x16x1` (algorithm
`246054`, version code `100400`, revision `62d3a262`).
[gfx942 timing results](results/gfx942-k0-alola-20261215/results.json)
[gfx942 correctness](results/gfx942-k0-alola-20261215/verification.json)
[gfx942 build manifest](results/gfx942-k0-alola-20261215/manifest.json)
[gfx942 paired analysis](results/gfx942-k0-alola-20261215/analysis.tsv)

The other gfx950 profile uses wide staging with LTO off. On `large`, it
took **12.05% less time** by paired median than the installed hipBLASLt
`MT32x32x32_MI16x16x1` solution (algorithm `62155`, version code `100400`,
revision `9811f2ea`). The middle half of paired changes ranged from
−12.38% to −11.83%. Installed
hipBLASLt led on the other three workloads. These results cover one run
per GPU.
[gfx950 timing results](results/gfx950-k0-alola-20261215/results.json)
[gfx950 correctness](results/gfx950-k0-alola-20261215/verification.json)
[gfx950 build manifest](results/gfx950-k0-alola-20261215/manifest.json)
[gfx950 paired analysis](results/gfx950-k0-alola-20261215/analysis.tsv)

## Wide-staging follow-up on Alola

Job `68881757` compared scalar and wide staging on MI300X (gfx942).
Job `68881758` repeated the MI355X (gfx950) comparison in a fresh
allocation on the original node. Job `68881751` ran the same gfx950 code
objects on an MI350X. The follow-up manifests match the generator hashes
of the scalar and wide LTO-off profiles built from `a53a1345a703` for the
initial Alola runs. The follow-up receipts do not record the runner's
source commit. Both profiles used prefetch 2 with LTO off and passed all
15 workloads against CPU GEMM
and installed hipBLASLt in all three jobs. Timing used 10 warmup rounds and 31
measured rounds.

On `large`, wide LLVM staging reduced paired median GPU time against the
installed hipBLASLt `MT32x32x32_MI16x16x1` solution by **13.13%** on MI300X
(algorithm `246054`) and **14.55%** on the fresh MI355X run (algorithm
`62155`). The middle half of paired changes ranged from −14.15% to
−12.21% on MI300X and from −14.99% to
−14.17% on MI355X. On MI350X the paired median reduction against that
same gfx950 solution was **15.13%** with a middle-half range of −16.25%
to −13.72%. Installed hipBLASLt led on
the other three timed cases on each GPU. In exact-algorithm repeats on
`large`, the 256×256 hipBLASLt solution took 85.61% less GPU time than
wide LLVM K0 on MI350X, and the 128×512 solution took 78.10% less on MI300X.
See the [MI350X](#performance-against-a-larger-hipblaslt-tile-on-mi350x)
and [MI300X](#performance-against-a-larger-hipblaslt-tile-on-mi300x)
comparisons for the algorithm IDs and run details.

Change in median GPU time per launch relative to the installed hipBLASLt solution. Positive values mean the generated kernel took longer.

| GPU | Workload | Scalar LLVM vs hipBLASLt | Wide LLVM vs hipBLASLt |
| --- | --- | ---: | ---: |
| MI300X | `aligned` | +73.88% | +7.17% |
| MI300X | `short-k` | +28.62% | +23.74% |
| MI300X | `k-tail` | +69.47% | +67.46% |
| MI300X | `large` | +55.16% | −12.96% |
| MI355X | `aligned` | +79.04% | +9.64% |
| MI355X | `short-k` | +33.66% | +27.52% |
| MI355X | `k-tail` | +74.59% | +73.03% |
| MI355X | `large` | +62.53% | −14.48% |
| MI350X | `aligned` | +79.22% | +8.78% |
| MI350X | `short-k` | +32.18% | +25.82% |
| MI350X | `k-tail` | +74.13% | +72.57% |
| MI350X | `large` | +65.00% | −14.63% |

[MI300X timing results](results/gfx942-k0-wide-alola-20261215/results.json) · [Correctness](results/gfx942-k0-wide-alola-20261215/verification.json) · [Build manifest](results/gfx942-k0-wide-alola-20261215/manifest.json) · [Paired analysis](results/gfx942-k0-wide-alola-20261215/analysis.tsv)

[MI355X timing results](results/gfx950-k0-mi355x-repeat-20261215/results.json) · [Correctness](results/gfx950-k0-mi355x-repeat-20261215/verification.json) · [Build manifest](results/gfx950-k0-mi355x-repeat-20261215/manifest.json) · [Paired analysis](results/gfx950-k0-mi355x-repeat-20261215/analysis.tsv)

[MI350X timing results](results/gfx950-k0-mi350x-repeat-20261215/results.json) · [Correctness](results/gfx950-k0-mi350x-repeat-20261215/verification.json) · [Build manifest](results/gfx950-k0-mi350x-repeat-20261215/manifest.json) · [Paired analysis](results/gfx950-k0-mi350x-repeat-20261215/analysis.tsv)

## Compare the rocKE split-K prototype on gfx942 and gfx950

The optional rocKE arm runs single-batch `large` on gfx942 and gfx950,
and `k-tail` on gfx950. It uses FP16 inputs, FP32 accumulation and output, and zero beta. Use a
matching ROCm container with an installed hipBLASLt catalog,
the wide prefetch-2 LLVM K0 object built with device LTO off, and the
rocKE symbol compiled for 64×64×32 tiles and two K slices. The
rocKE object uses three pointers followed by three 32-bit dimensions and
accumulates into a dense FP32 buffer.

To build the rocKE object, use the Python package from rocKE revision
`f96070e5e14b180c5a01b5b445a705fe96ef243a` and AMD Clang 22. Set
`rocke_python` to that checkout's `rocke/platform/python` directory and
`LLVM_BIN` to the matching compiler's `bin` directory.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
target=gfx950   # Use gfx942 for the other large comparison.
PYTHONPATH="$rocke_python" ROCKE_BACKEND=python \
  python3 -B "$bench/rocke-k0-gfx950.py" --target "$target" >rocke-k0.ll
"$LLVM_BIN/clang++" -x ir -S --target=amdgcn-amd-amdhsa -mcpu="$target" \
  -nogpulib -O2 rocke-k0.ll -o rocke-k0.s
"$LLVM_BIN/llvm-mc" --triple=amdgcn-amd-amdhsa --mcpu="$target" \
  --filetype=obj rocke-k0.s -o rocke-k0.o
"$LLVM_BIN/ld.lld" -shared rocke-k0.o -o rocke-k0.hsaco
rocke_image=rocke-k0.hsaco
rocke_symbol=$(sed -n 's/^define amdgpu_kernel void @\([^ (]*\).*/\1/p' rocke-k0.ll)
```

Build the existing benchmark executable inside the container. Set
`ROCM_PATH` to the installed SDK path and set `k0_image`, `k0_symbol`,
`rocke_image`, and `rocke_symbol` to the code objects and their entry
points. Save the run log in an access-controlled directory.

```sh
bench=projects/hipblaslt/tensilelite-codegen/bench
rocm="${ROCM_PATH:-/opt/rocm}"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" "$bench/k0-bench.cpp" \
  -L"$rocm/lib" -L"$rocm/lib64" -lhipblaslt -lamdhip64 -o k0-bench

umask 077
LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  ./k0-bench --target "$target" --rocke "$rocke_image" "$rocke_symbol" \
  0 10 31 large "$k0_symbol" wide "$k0_image" control "$k0_image" \
  --time-hipblaslt --batch-timing >comparison.tsv
```

The rocKE arm computes `Dᵀ = Bᵀ · Aᵀ`. The `large` case reuses the
original A buffer, repacks B once for timing, and reports B packing and
upload separately. Replace `large` with `k-tail` to test the padded K
route. Each timed rocKE launch includes zeroing the split-K
accumulator and copying the dense result into D with its original
leading dimension (4,103 for `large`). All arms share the number of launches
per sample and the device-event timing method. The duplicate LLVM image
shows timing variation within an allocation.

Before sampling, the runner checks every FP32 output and padding slot
against the CPU reference with exact equality. An off-diagonal precision
fixture requires `2049.0` after two consecutive launches, with the
second term first in the same K slice and then in the other slice. FP16
rounding would produce `2048.0`. After sampling, the runner checks a
multi-launch batch again and records the actual hipBLASLt algorithm and
kernel name.

The initial on-device check used an unoptimized rocKE object to exercise
the dispatch and output path on MI350X. All four arms passed both
precision cases, each with 16,777,216 outputs and 28,696 canary slots per
arm. The runner also passed the standard LLVM and hipBLASLt correctness
check with the optional arm disabled.

### Performance on MI350X

Two separate allocations on one MI350X node ran the `4096³` single-batch comparison
with FP16 inputs and an FP32 destination. All arms passed exact CPU
comparison, including both FP32 precision cases and every destination
canary, before 10 warmup rounds and 31 shuffled paired rounds. Each sample
timed two launches with HIP stream events. The post-timing check passed
after two more launches per arm.

The benchmark used source from `bbde627e9ba`. It reused the wide prefetch-2,
LTO-off LLVM K0 object from `a53a1345a703` with SHA-256
`49972afeccf9d4cb8fca2c26d03500d1e6214d83cff4fb5037393566b716aefe`.
The rocKE Python lowerer and the Clang 22 `-O2` recipe above produced object
SHA-256 `88830a628230f9028717a5297198ae917f9b9b0adeeb46e514d9ecc82abf3a8d`.
Installed hipBLASLt selected `MT32x32x32_MI16x16x1` in both allocations
(algorithm `62155`, version code `100400`, revision `9811f2ea`).
HIP reported runtime and driver version code `71460850`.

| Paired GPU time | First allocation median (p25–p75) | Fresh allocation median (p25–p75) |
| --- | ---: | ---: |
| rocKE split-K vs wide LLVM K0 | +353.59% (+343.70% to +362.49%) | +357.32% (+337.41% to +365.97%) |
| rocKE split-K vs selected hipBLASLt | +307.86% (+283.68% to +333.45%) | +302.33% (+284.67% to +333.45%) |
| Wide LLVM K0 vs selected hipBLASLt | −10.00% (−15.83% to −5.38%) | −11.81% (−16.50% to −5.00%) |
| Identical LLVM image vs wide LLVM K0 | −5.48% (−12.07% to −0.18%) | −4.12% (−9.87% to +0.75%) |

Positive values indicate longer GPU time. The rocKE gap exceeded the
identical-image control in both allocations. The wide LLVM K0 and
hipBLASLt ranges overlapped the control's variation. These results cover the
tested split-K tile and the named hipBLASLt solution on this workload.

A separate 31-sample diagnostic inserted stream events between the three
rocKE operations. The median per-sample shares were 93.4% for the GEMM,
6.2% for the output copy and 0.4% for the workspace reset. The paired
comparison includes all three device operations and amortizes the
one-time host B repack and upload.

### Performance for the padded K-tail case on MI350X

The `k-tail` workload has logical dimensions `1024 × 1024 × 1025`.
The rocKE split-K path pads both FP16 operands with 63 zero terms per
row, producing two 544-term K slices for a physical K of 1088. This
adds 6.15% to the K work. The runner reports the one-time A padding,
B repack, and input upload together as `rocke_input_setup_host_us`. The
device samples include workspace reset, GEMM, and padded output copy.

One MI350X allocation used the same code objects and hipBLASLt solution
as the large runs. All four arms passed exact checks for 1,048,576
outputs and 7,192 padding canaries. The last of three FP32 sentinel
cases placed its second term at the final logical K position. The run
used 10 warmup rounds, 31 paired rounds, and 32 launches per sample.

| Paired GPU time | Median (p25–p75) |
| --- | ---: |
| Padded rocKE split-K vs wide LLVM K0 | +121.55% (+120.86% to +122.11%) |
| Padded rocKE split-K vs selected hipBLASLt | +278.54% (+276.20% to +280.69%) |
| Wide LLVM K0 vs selected hipBLASLt | +70.81% (+69.77% to +71.90%) |
| Identical LLVM image vs wide LLVM K0 | −0.03% (−0.43% to +0.65%) |

The selected hipBLASLt solution, `MT32x32x32_MI16x16x1` (algorithm
`62155`, version code `100400`, revision `9811f2ea`), led on this shape.

### Double-buffered rocKE pipeline diagnostic on MI350X

A separate `large` run changed only the rocKE pipeline from `mem` to
`compv4` in the emitter. Both rocKE objects used the same 64×64×32 tile,
split-K count, Python lowerer and Clang 22 `-O2` settings. All five arms
passed exact output, canary, and FP32 sentinel checks in the measured
allocation. The `compv4` object had SHA-256
`448d9bd51a5a6cb4a97af4257bfd21959e3f60f67f2f53b24aa7812d42961225`.

Across 31 paired rounds, `compv4` took a median 4.15% less GPU time than
`mem` (middle half 3.34% to 6.20% less). The duplicate LLVM image was
5.40% slower by median (middle half +0.23% to +12.33%), so this run did
not resolve the pipeline effect above the variation. The `compv4` arm
took 4.78× the paired GPU time of wide LLVM K0 and 4.00× the named
hipBLASLt solution recorded above, with reset and scatter included.

### Performance on MI308X

The gfx942 run used one MI308X and the same `4096³` FP16-input, FP32-output
workload. All four arms passed exact CPU and padding checks before and
after timing, including both FP32 sentinel placements before timing.
The run used 10 warmup rounds, 31 paired rounds, and one launch per
sample. The rocKE object had SHA-256
`62967d7bf61df1e0bf4c17131fb8ffe9f2145f08e72339993bdbda08d25968f2`.
Wide prefetch-2 LLVM used object
`0b71ac2752cd6df4c3929ac680a9c9428307e49dbb269b0e498028cd09bb46e8`.
Installed hipBLASLt selected `MT32x32x32_MI16x16x1` (algorithm
`246054`, version code `100400`, revision `62d3a262`).

| Paired GPU time | Median (p25–p75) |
| --- | ---: |
| rocKE split-K vs wide LLVM K0 | +371.26% (+370.44% to +371.50%) |
| rocKE split-K vs selected hipBLASLt | +346.65% (+346.45% to +347.12%) |
| Wide LLVM K0 vs selected hipBLASLt | −5.16% (−5.26% to −5.08%) |
| Identical LLVM image vs wide LLVM K0 | −0.01% (−0.13% to +0.10%) |

### Performance against a larger hipBLASLt tile on MI350X

A separate `4096³` run asked the installed hipBLASLt heuristic for 32
candidates under the same 128 MiB workspace cap. The first result was
again algorithm `62155` with a 32×32 tile. The first returned candidate
with both tile dimensions at least 64 was algorithm `63943`, with a
256×256 tile and zero workspace, in version code `100400`, revision
`9811f2ea`.

The 256×256 kernel and both copies of the same wide LLVM K0 image passed
exact checks against the CPU reference, including destination padding.
Over 31 paired rounds after 10 warmup rounds, timing two launches per
sample, the 256×256 kernel took **85.65% less GPU time** than wide LLVM K0
(middle half 85.49% to 85.76% less). The duplicate LLVM image was 0.37%
faster by paired median (middle half −1.07% to +1.04%). The earlier
wide LLVM result applies to the 32×32 hipBLASLt solution.

The installed `hipblaslt-bench` independently screened the 32 heuristic
results on MI350X. It used the same T/T layouts, leading dimensions,
FP16 input, FP32 output, and 128 MiB workspace cap. All 32 candidates
reported zero CPU norm error with integer initialization. The second
heuristic result, corresponding to algorithm `63943` in the K0 query,
had the shortest reported time. The first heuristic result took 6.55×
its time in this sequential screen. The native tool used its host timer
with 10 cold iterations and 31 timed iterations.

```sh
hipblaslt-bench --function matmul --device 0 -m 4096 -n 4096 -k 4096 \
  --batch_count 1 --transA T --transB T --lda 4096 --ldb 4096 --ldc 4101 --ldd 4103 \
  --a_type f16_r --b_type f16_r --c_type f32_r --d_type f32_r --compute_type f32_r \
  --alpha 1 --beta 0 --initialization rand_int --verify --workspace 134217728 \
  --algo_method heuristic --requested_solution 32 --cold_iters 10 --iters 31
```

### Repeat with an explicit hipBLASLt algorithm

Use `--hipblaslt-algorithm INDEX` with `--time-hipblaslt` and one or more
explicit `--case` options. The runner checks support for the requested
solution and applies the existing 128 MiB workspace limit. It uses
that solution for both correctness and timing of each named case.
Other correctness workloads use the heuristic. Algorithm indices
belong to the installed catalog, so match the library version and
revision when repeating a result.

```sh
python3 -B "$bench/gfx90a.py" run --rocm "$rocm" --manifest "$manifest" \
  --output "$run_dir/explicit-63943" --case large --time-hipblaslt \
  --hipblaslt-algorithm 63943 --batch-timing --warmups 10 --rounds 31
```

Use a gfx950 manifest with the wide prefetch-2, device-LTO-off profile as
the baseline to repeat this comparison. The runner records the actual
algorithm, revision, kernel, and workspace in both its verification and
timing results. The standalone runner also accepts
`--hipblaslt-algorithm INDEX` after `--target` and before `--rocke`.

The MI350X repeat used the same wide LLVM image and installed catalog.
All 15 correctness cases passed, and the timing record matched the
requested solution in the `large` correctness record. Across 31 paired
rounds, algorithm `63943` took **85.61% less GPU time** than wide LLVM
K0 (middle half 85.51% to 85.76% less). The identical LLVM control
had a paired median of −0.41% (middle half −0.98% to +0.33%).

A separate run in the same allocation passed both FP32 precision
placements and the exact CPU and padding checks with the 64×64 rocKE
split-K object, wide LLVM K0, the duplicate LLVM image, and algorithm
`63943`. The steady-state sequence includes the rocKE reset and output
copy. Wide LLVM K0 took 7.03× the paired GPU time of the 256×256
hipBLASLt solution (middle half 6.78× to 7.35×). The rocKE prototype took
33.27× (middle half 31.42× to 34.87×). Each sample timed two launches
after 10 warmup rounds.

### Performance against a larger hipBLASLt tile on MI300X

The same 32-candidate query on one MI300X returned the 32×32 algorithm
`246054` first. The first result with both tile dimensions at least 64
was algorithm `252336`, a 128×512 tile with zero workspace, from
hipBLASLt version code `100400`, revision `62d3a262`.

The 128×512 solution and both copies of the previously identified gfx942
wide LLVM image passed exact CPU and output padding checks on `4096³`.
The library solution took **78.01% less paired GPU time** (middle half
77.80% to 78.29% less) across 31 paired rounds with one launch per sample
and 10 warmup rounds. The duplicate LLVM image was 0.38% slower by paired
median (middle half −1.00% to +1.40%). This run used an MI300X and the
earlier gfx942 rocKE comparison used an MI308X.

A fresh MI300X allocation explicitly selected algorithm `252336` and
passed all 15 correctness cases. It reproduced the advantage at
**78.10% less paired GPU time** than wide LLVM (middle half 77.93% to
78.31% less). The same-image control had a paired median of −0.13%
(middle half −1.30% to +0.80%). The separate four-arm run in that
allocation also verified the gfx942 rocKE 64×64 object, including
both FP32 sentinel placements. In that run rocKE took 3.85× the wide
LLVM time and 17.47× the time of algorithm `252336` by paired median.

On gfx950, an exact `large` correctness check with algorithm `64013`
also passed. That solution required 44 MiB of workspace, within the
same 128 MiB cap.

### Local gfx90a catalog coverage

On one local MI210, the container with the gfx90a ROCm 10.2 SDK returned
one candidate when asked for 32. Enumerating the installed catalog for
the exact transpose and data-type combination and checking workload
support also yielded one solution. Algorithm `16093`
(`MT32x32x32_MI16x16x1`, version code `100500`, revision `8faffed0f`)
passed CPU and padding verification with wide LLVM on `large`. That
installed catalog supplied no larger-tile comparison for these layouts.

### Performance with a larger rocKE tile on MI350X

For the gfx950 `large` case, use `--tile 128` with the rocKE emitter
and pass `--rocke-tile 128` immediately after `--rocke IMAGE SYMBOL`
in the standalone benchmark. The launch uses 128×128×32 tiles with
the same 256 threads, two K slices, FP32 accumulation, and
reset-and-scatter sequence. The default 64×64 configuration also
supports gfx942 and the gfx950 K-tail case.

Two MI350X allocations compared 64×64 and 128×128 tiles with the `mem`
pipeline, wide LLVM K0, the duplicate LLVM image, and hipBLASLt
algorithm `63943`. Every arm passed both FP32 sentinel placements and
all output and padding checks. The runs used 10 warmups and 31 paired
rounds with two launches per sample. The 128×128 object had SHA-256
`b6e35b7ef30dc0b9ee77e5910ac21d20f39557f695d57f64339ed9eb619fd9c9`.

| Paired change in GPU time | First allocation median (p25–p75) | Fresh allocation median (p25–p75) |
| --- | ---: | ---: |
| rocKE 128×128 vs 64×64 | −44.81% (−46.50% to −43.37%) | −44.87% (−46.29% to −43.79%) |
| rocKE 128×128 vs wide LLVM K0 | +178.91% (+159.41% to +186.01%) | +178.93% (+156.81% to +183.04%) |
| Identical LLVM image vs wide LLVM K0 | +1.05% (−1.47% to +15.30%) | +2.75% (−1.03% to +14.46%) |

The 128×128 variant took 18.44× and 18.39× the GPU time of the 256×256
hipBLASLt solution. A separate seven-arm diagnostic also passed both
sentinels and exact correctness for a 128×128 `compv4` variant and a
256×128 `mem` variant. They took 3.27% and 4.76% less paired GPU time
than 128×128 `mem`, respectively. The duplicate LLVM control's middle
half ranged from −2.72% to +3.06% in that diagnostic. The 256×128
variant still took 2.64× wide LLVM K0 and 17.41× hipBLASLt.

### Performance of diagnostic LLVM geometries on MI350X

The scratch generator kept depth 32, prefetch 2, device LTO off, and one
16×16×16 MFMA tile per wave. It used 256 threads for 32×32, 512 for
64×32 and 32×64, and 1,024 for 64×64. The 32×32 wide-both reference
rebuilt from the same generator and toolchain with identical bytes.
The harness set the workgroup count for each tile while preserving the
176-byte argument segment. All five diagnostic profiles passed all 15
workloads against the CPU reference and installed hipBLASLt.

On `large`, 64×32 with A-only staging took 10.83% less paired GPU time
than 32×32 with A-only staging. Widening B to two FP16 elements per
load then reduced the 64×32 profile's time by another 17.31% in a
separate paired run. In the final comparison, the compiler used four
or two FP16 elements per wide load to fit the number of participating
threads.

| LLVM tile | FP16 values per A/B load | Paired change vs 32×32 wide-both, median (p25–p75) |
| --- | --- | ---: |
| 32×32 | 4 / 1 | +51.55% (+49.36% to +53.38%) |
| 64×32 | 4 / 1 | +33.88% (+32.75% to +35.46%) |
| 64×32 | 4 / 2 | +10.37% (+9.86% to +11.42%) |
| 32×64 | 2 / 4 | −2.34% (−3.47% to −1.25%) |
| 64×64 | 2 / 2 | +3.04% (+1.80% to +4.94%) |

The fresh `large` allocation used a duplicate of the 32×32 wide-both
object as its control. The 32×64 profile took **2.68% less paired GPU
time** (middle half 1.69% to 3.46% less) across 31 rounds with two
launches per sample, after 10 warmup rounds. The duplicate control's
paired median was +0.29% (middle half −0.72% to +1.38%). The selected
256×256 hipBLASLt solution, algorithm `63943`, took 85.60% less time
than 32×32 wide-both in that allocation.

The 32×64 object had SHA-256
`628f729a4632c3f35818d0f87550ad42a44c98fdd44d02b61aa5de382ed06c63`.
Its experimental configuration came from `094b13b6f55`.

A further allocation checked the other timed shapes against the
same 32×32 reference. Each row used 31 paired rounds after 10 warmups.
Both images and hipBLASLt algorithm `62155` passed exact output and
padding verification. The aligned change overlaps the control.

| Workload | Launches per sample | 32×64 change, median (p25–p75) | Identical control, median (p25–p75) |
| --- | ---: | ---: | ---: |
| `aligned` | 64 | −0.65% (−1.01% to −0.40%) | −0.18% (−0.56% to +0.06%) |
| `short-k` | 256 | −1.29% (−1.55% to −1.13%) | +0.02% (−0.14% to +0.31%) |
| `k-tail` | 32 | −4.16% (−4.38% to −3.63%) | +0.09% (−0.27% to +0.61%) |

Apply the experiment patch to an isolated checkout of `094b13b6f55`.
Build `generator-llvm-ordinary` with `TL_ENABLE_LLVM_ORDINARY=ON`,
`TL_ENABLE_LLVM_LDS_PILOT=ON`, and `TL_ENABLE_LLVM_K0_WIDE_STAGING=ON`.
Use the pinned LLVM 22 SDK with LTO off and assemble and link the output
of `--emit-config k0 --target gfx950`. Pass the linked object to the
standalone benchmark with label `llvm-32x64-both` and load two copies
of the 32×32 wide-both reference under separate labels.
[Experiment patch](results/gfx950-llvm-geometry-20261217/llvm-32x64.patch)

## Compare gfx950 K0 wave fragments

The 64×32 and 64×64 LLVM K0 configurations each use 256 work-items.
They share operands between multiple MFMA output fragments in a wave.
Build them alongside 32×64 and vary the prefetch depth.

```bash
python3 -B bench/gfx90a.py build --target gfx950 --staging wide \
  --prefetch 0 --prefetch 1 --prefetch 2 --lto off --lto on \
  --include-32x64-mfma32 --include-multifragment --lds-b-padding 8 \
  --lds-b-read transpose --output "$run_dir/gfx950-fragments"
python3 -B bench/gfx950-lds-profile.py \
  --manifest "$run_dir/gfx950-fragments/manifest.json" \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$gfx950_sim_config" --output "$run_dir/gfx950-fragments-profile"
```

Use the manifest with the existing `verify` and `run` commands on
gfx950. It tells the benchmark how many rows, columns and work-items
each generated kernel covers. The emulator counts and code-object
resources are in the [wave-fragment report](results/gfx950-k0-wave-fragments-20261217/README.md).

## Compare gfx950 K0 direct LDS copies

For 64×64 K0, compare 16-byte global loads followed by LDS writes
with LLVM's direct global-to-LDS instruction. Both options use the
same compact LDS layout and fall back for partial tiles and unaligned
addresses. Prefetch 0, 1 and 2 give the direct copy one, two and three
LDS banks respectively.

```bash
python3 -B bench/gfx90a.py build --target gfx950 --staging wide \
  --prefetch 0 --prefetch 1 --prefetch 2 --lto on --lto off \
  --include-multifragment --lds-b-read transpose \
  --lds-copy register128 --lds-copy direct128 --output "$run_dir/gfx950-lds-copy"
python3 -B bench/gfx950-lds-profile.py \
  --manifest "$run_dir/gfx950-lds-copy/manifest.json" \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$gfx950_sim_config" --output "$run_dir/gfx950-lds-copy-profile"
```

Run the same manifest on gfx950 for correctness and timing against the
existing references. The [direct LDS copy report](results/gfx950-k0-direct-lds-20261217/README.md)
shows the emitted form and the CPU replay results.

The same build command accepts `--lds-copy interleaved128` for PGR1 and PGR2.
It reads the current LDS bank before issuing direct copies into a future bank.
The [interleaved LDS report](results/gfx950-k0-interleaved-lds-20261217/README.md)
shows where LLVM placed the waits and which images passed the CPU checks.

To compare larger macro tiles with the same MFMA builder, add
`--include-large-tiles` and `--include-256-tiles`.
The [large tile report](results/gfx950-k0-large-tiles-20261217/README.md)
shows which images use more LDS or spill registers, and gives the build command.

On gfx90a and gfx942, add `--lds-copy register32 --lds-copy direct32`
to a `--staging wide` build. The [32-bit direct LDS report](results/gfx90a-gfx942-k0-direct-lds-20261217/README.md)
shows the cross-target verification and instruction counts.

For a smaller hardware run, pass `--profile NAME` once per image to
`verify` or `run`. Use the exact keys in the manifest's `profiles` object.
Include the manifest's baseline, or pass `--baseline NAME` to select a
different control. The K1 runner accepts the same flags with `--manifest`.
Each selected image still passes correctness before the runner records timing.

## Time grouped K1 separately

Reuse the generator from the matrix and set `run_dir` to the directory printed
by the full comparison. K1 repeats its correctness checks before timing.

```sh
run_dir=/path/to/tensilelite-gfx90a.XXXXXX
rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
bench="$run_dir/src/projects/hipblaslt/tensilelite-codegen/bench"
LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  python3 -B "$bench/gfx90a-k1.py" --rocm "$rocm" \
  --compiler /usr/bin/clang++-20 --device "${HIP_DEVICE:-0}" \
  --generator "$run_dir/matrix/build/scalar/generator-llvm-ordinary" \
  --output "$run_dir/k1-timing" --rounds 33 --warmups 5
```

HIP events cover one grouped dispatch on the same stream for installed
hipBLASLt and for each LLVM argument route. The output includes raw TSV
samples and JSON medians, quartiles and paired changes. To check the linked
K1 image on a CPU machine, use `--build-only` in place of the timing options.

## Verify gfx1250 K0 and K1 in rocJitsu

The shared LLVM generator builds gfx1250 K0 with four Wave32 waves per
32×32 workgroup tile. Each wave computes a 16×16 tile with FP16
`v_wmma_f32_16x16x32_f16` and accumulates in FP32. The low and high halves
of a wave read K offsets 0–7 and 16–23, or 8–15 and 24–31, respectively.
Each lane stores eight consecutive columns in its output row. The kernel
keeps the original K0 argument records and uses 128 work-items per
workgroup. `--emit-config k0 --target gfx1250` uses prefetch 0 and supports
both device LTO settings. An explicit K0 YAML request accepts
`PrefetchGlobalRead` 0, 1 or 2.

The CPU checks were run with host Clang 20.1.2 and the ROCm 7.2.4 AMD LLVM
22.0.0git SDK. The gfx1250 CTest checks repeatability, the WMMA instruction,
the ELF launch ABI, and rejection of prefetch 3. It checks all three K0
prefetch requests and compares YAML prefetch 0 with `--emit-config k0`.

From the standalone `tensilelite-codegen` directory, set `llvm_config` to
the SDK's `llvm-config` and `llvm_bin` to the matching directory containing
`llvm-mc`, `llvm-readobj` and `ld.lld`. Set `llvm20_bin` to the LLVM 20.1.2
tools used by the existing byte-for-byte fixture tests.

```bash
cmake -S . -B build-gfx1250 -DCMAKE_BUILD_TYPE=Release \
  -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
  -DTL_ENABLE_LLVM_LTO=OFF -DTL_LLVM_CONFIG="$llvm_config" \
  -DTL_LLVM_MC="$llvm20_bin/llvm-mc" -DTL_LLVM_READOBJ="$llvm20_bin/llvm-readobj" \
  -DTL_LLVM_ORDINARY_MC="$llvm_bin/llvm-mc" -DTL_LLVM_ORDINARY_READOBJ="$llvm_bin/llvm-readobj"
cmake --build build-gfx1250 --target generator-llvm-ordinary --parallel
ctest --test-dir build-gfx1250 -R '^llvm-k[01]-gfx1250-kernel$' --output-on-failure

gen=build-gfx1250/generator-llvm-ordinary
"$gen" --emit-config k0 --target gfx1250 --output build-gfx1250/k0.s
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
  build-gfx1250/k0.s -o build-gfx1250/k0.o
"$llvm_bin/ld.lld" -shared --no-undefined build-gfx1250/k0.o -o build-gfx1250/k0.hsaco
```

The rocJitsu replay loads the code object directly and dispatches it using the
original 176-byte K0 launch packet. It uses the simulator's AQL queue because
the ROCm 7.2.4 HIP runtime used for this check does not enumerate gfx1250.
The replay checks each output and padding slot against the same CPU GEMM
oracle used by the K0 benchmark. Five cases cover one tile, multiple tiles
and K blocks, edge tiles with a short K, strided batches with beta and a
K tail, and zero alpha. All 10,734 GEMM outputs and 1,830 padding slots
matched in the functional `gfx1250_mi455x.json` model. Two additional
pointer-array cases use separate addresses for each batch and four distinct
byte offsets. The staggered case covers several M and N tiles and assigns
a different initial K block to some workgroups. All 7,346 output values
and 1,020 padding slots matched. Redirecting only the second batch's A
pointer to the first batch failed the comparison in the second batch.
Four split-K cases check all 2,640 workspace values for interleaved and
coalesced ownership, including an empty split. The replay checks the
workspace guards and confirms that the kernel leaves final D untouched.
The CPU conversion oracle combines the two observed planes and checks
the result against CPU GEMM. A one-float workspace offset error changes a
guard and fails. Pass `--conversion-image` to also run the original gfx1250
writer's converter in the same simulator session. It matched all 1,792
final D slots across the four cases, including padding. Physical GPU
performance remains unmeasured.

The direct-output replay passes null A/B for alpha zero and null C for
beta zero. Twelve more cases cross FP16 and FP32 strided bias with
identity, ReLU, clamp, GELU, sigmoid and SiLU on edge tiles with row
scales and active beta. Identity, ReLU and clamp match exactly. The
three exponential functions use an absolute error limit of 0.0002 against
the host formulas. Every case checks D padding. Disabling clamp in the
launch packet changes 482 output cells and fails the comparison. These
cases use finite inputs.

To reproduce, use the rocJitsu source at ROCm/rocm-systems commit
`e87e18890e8f55caf444e6d7051c2a9e33c67b49`. Append this target to the end of
`emulation/rocjitsu/CMakeLists.txt` in a local checkout and pass the absolute
path to this `bench` directory as `TENSILELITE_BENCH_DIR` when configuring.

```cmake
add_executable(gfx1250_gemm_replay "${TENSILELITE_BENCH_DIR}/gfx1250-gemm-rocjitsu.cpp")
target_include_directories(gfx1250_gemm_replay PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(gfx1250_gemm_replay PRIVATE
    rocjitsu_analysis rocjitsu_code rocjitsu_code_object rocjitsu_executable
    rocjitsu_isa rocjitsu_isa_registry simdojo rocjitsu_kmd rocjitsu_vm
    rocjitsu_vm_amdgpu rocjitsu_cu_execution rocjitsu_plugin_logging
    rocjitsu_plugin_race_detector rocjitsu_plugin_throughput rocjitsu_plugin_instruction_mix
    rocjitsu_plugin_lds_banks rocjitsu_plugin_loader rocjitsu_vm_risc_v
    rocjitsu_config rocjitsu_dbt_config rocjitsu_ip_discovery rocjitsu_pci flatbuffers)
include(rj_configure_target)
rj_configure_target(gfx1250_gemm_replay PRIVATE_INCLUDES)
target_compile_options(gfx1250_gemm_replay PRIVATE -fexceptions)
```

```bash
# rocjitsu_src points to the checkout's emulation/rocjitsu directory.
cmake -S "$rocjitsu_src" -B "$rocjitsu_build" -DTENSILELITE_BENCH_DIR="$PWD/bench"
cmake --build "$rocjitsu_build" --target gfx1250_gemm_replay --parallel
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' build-gfx1250/k0.s)
"$rocjitsu_build/gfx1250_gemm_replay" "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  build-gfx1250/k0.hsaco "$symbol"
```

To run both kernels through CTest, configure the generator build with the
replay executable and functional simulator configuration. An optional
converter also runs the second device dispatch in the K0 test.

```bash
cmake -S . -B build-gfx1250 \
  -DTL_ROCJITSU_GFX1250_RUNNER="$rocjitsu_build/gfx1250_gemm_replay" \
  -DTL_ROCJITSU_GFX1250_CONFIG="$rocjitsu_src/configs/gfx1250_mi455x.json" \
  -DTL_ROCJITSU_GFX1250_CONVERTER="$original_gfx1250_helpers"
ctest --test-dir build-gfx1250 -L rocjitsu --no-tests=error --output-on-failure
```

The optional conversion check uses the original gfx1250 `Kernels.so-000-gfx1250.hsaco`
from the F1 preservation capture. Its SHA-256 is
`00d5bdf30791a912984da48aca0c9131cb4e51f93ceea257cddfe247baa136a7`.
The runner loads the unmodified `Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1`
descriptor. It sends the 128-byte host packet followed by the runtime-managed
fields at the offsets declared in the code object. It checks both workspace
planes before dispatching conversion, then checks final D and the unchanged
workspace.

```bash
"$rocjitsu_build/gfx1250_gemm_replay" "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  build-gfx1250/k0.hsaco "$symbol" --conversion-image "$original_gfx1250_helpers"
```

Use a separate CMake build directory and `-DTL_ENABLE_LLVM_LTO=ON` to
build the same requests with device LTO. Set `TL_LLVM_DEVICE_CLANG` to
the AMD Clang from the matching LLVM SDK. The link consumes the gfx1250
tile-count helper bitcode and inlines it into both kernels. The LTO-on
and LTO-off images match the same CPU outputs in rocJitsu, including
split-K conversion and both grouped routes. With the pinned SDK at O2,
the linked metadata reports 74 → 70 SGPRs for K0 and 72 → 66 for K1.
VGPR counts remain 70 and 68 respectively. GPU timings are needed to
determine whether the change affects runtime.

To build the optional K0 wide-A path, use a separate CMake directory with
`-DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_LLVM_K0_WIDE_OPERAND=a`.
For a valid A row with a 16-byte aligned starting address and a complete
32-element reduction block, the builder requests two 16-byte loads. They
cover the same two eight-element groups as the scalar path. An unaligned
row or a partial K block falls back to the scalar code. B uses scalar
loads. The default scalar build remains available.

Use `-DTL_LLVM_K0_WIDE_OPERAND=b` to stage B. For an aligned, full 32×32
tile of B, each work-item loads eight neighboring FP16 values from global
memory and writes them into a shared 2 KiB LDS tile. The four waves read
their WMMA fragments from that tile. A barrier publishes the writes and a
second barrier completes the reads before the next K block can reuse
the tile. Partial columns, partial K and unaligned inputs use scalar B
loads. Selecting `both` enables the wide A and B paths together.
CTest checks the expected global loads, fallback loads, LDS waits,
and the launch ABI for the selected build.

For an aligned full output tile with `both` staging, prefetch 1 issues
two groups of global reads and prefetch 2 issues three. Each group is
two wide A loads and one wide B load. LLVM waits for the oldest group
before publishing B to LDS and leaves younger reads pending across WMMA.
The same LDS tile is reused after its readers finish. The last partial
K block uses bounds-checked loads. With prefetch enabled, edge output
tiles, unaligned operands and the other staging choices use the guarded
register queue. LLVM can fully drain that queue before WMMA.

To replay one prefetch variant directly, use `--emit-k0-yaml`
with `bench/k0-prefetch2.yaml` or a copy with `PrefetchGlobalRead: 1`,
then assemble and link the output as above. Add `--prefetch-grid` to the
rocJitsu command to check 660 cases around the queue's fill, steady loop
and drain, including zero K, aligned and unaligned rows, edge tiles,
two batches and high memory addresses.

Add `--operand-grid` to the K0 replay command to run 16,384 cases against
CPU GEMM. It crosses M and N values on both sides of the half-wave and
workgroup tile boundaries, K from 1 through 64, and four input memory
layouts. The layouts include aligned bases, odd strides, and independently
shifted A and B bases. Every dispatch compares D and its padding.

Use `--fractional-grid` to run 11,664 additional cases with deterministic
fractional FP16 inputs and matrix addresses above 4 GiB. The oracle
uses independent fixed-point dot products, with exact FP32 sums for
the generated inputs. It covers one or two batches, negative alpha,
beta zero or one, and K values through 513. It verifies every output
and all D padding.

Use `--mapping-grid` to check that prefixes of a physical launch write
only the tiles expected by the host mapping. It runs 780 launches across
square and rectangular tile grids, positive and negative block sizes,
whole-grid and chunked XCC striping, and a final stripe with fewer groups.
It keeps the full logical group count in the launch packet and checks
every D element that should remain unwritten.

Grouped K1 uses the same wave32 WMMA builder with one 16×16 wave per
workgroup. It preserves the captured 144-byte launch layout and
196-byte external record stride. In rocJitsu, both the packed and
external routes pass the standard three-record launch and the skewed
nine-record holdout. Together they match 46,112 CPU GEMM values and
preserve 8,018 padding slots. A separate three-record launch gives
each record its own scale, FP16 or FP32 bias and activation choice.
Both layouts matched all 1,790 output values across the two routes.
Shifting A by one FP16 element or clearing the bias pointer in the
second external record fails only that record.

```bash
"$gen" --emit-config k1 --target gfx1250 --output build-gfx1250/k1.s
"$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj   build-gfx1250/k1.s -o build-gfx1250/k1.o
"$llvm_bin/ld.lld" -shared --no-undefined build-gfx1250/k1.o -o build-gfx1250/k1.hsaco
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2}' build-gfx1250/k1.s)
"$rocjitsu_build/gfx1250_gemm_replay" "$rocjitsu_src/configs/gfx1250_mi455x.json"   build-gfx1250/k1.hsaco "$symbol" --k1
```

#### Try gfx1250 K1 prefetch

The default K1 request and explicit prefetch 0 both use scalar staging.
For a prefetch 1 or 2 image, configure the generator with
`-DTL_LLVM_GFX1250_K1_STAGING=wide` to stage both operands. The other choices
are `scalar`, `wide-a`, `wide-b` and `wide-transpose`. This setting applies to K1 and the
existing K0 staging settings apply to K0.

```bash
cmake -S . -B build-gfx1250 -DTL_LLVM_GFX1250_K1_STAGING=wide
cmake --build build-gfx1250 --target generator-llvm-ordinary --parallel
python3 -B bench/gfx90a-k1.py --target gfx1250 \
  --generator build-gfx1250/generator-llvm-ordinary --llvm-bin "$llvm_bin" \
  --output "$run_dir/gfx1250-k1-wide-p2" --build-only --prefetch 2 --staging wide
image="$run_dir/gfx1250-k1-wide-p2/k1.hsaco"
symbol=$(awk '$1 == ".amdhsa_kernel" {print $2; exit}' "${image%.hsaco}.s")
replay="$rocjitsu_build/gfx1250_gemm_replay"
sim="$rocjitsu_src/configs/gfx1250_mi455x.json"
"$replay" "$sim" "$image" "$symbol" --k1
"$replay" "$sim" "$image" "$symbol" --k1-prefetch-grid
"$replay" "$sim" "$image" "$symbol" --k1-all-tail-grid
"$replay" "$sim" "$image" "$symbol" --k1-record-boundaries
"$replay" "$sim" "$image" "$symbol" --k1-mapping-grid
"$replay" "$sim" "$image" "$symbol" --k1-late-mapping-grid
```

The grouped grid uses the same seeded inputs through the packed and external
records. It rotates the record order and checks per-record FP16 and FP32 bias,
activation, beta, alignment, empty reductions and K tails. Both the records
and their matrix addresses are above 4 GiB. The replay checks every output
and its padding against CPU GEMM.

The all-tail grid checks every K from 0 through 223 with aligned rows and
odd A or B strides. It covers every remainder after zero through six
complete WMMA K blocks in both grouped routes.

The record-boundary check grows the group to 129 records. Empty M and N
records sit next to active records to exercise repeated workgroup offsets
in the packed table and in the external scan.

The mapping grid launches prefixes of the full workgroup grid and checks
exactly which tiles each prefix can write. It exercises positive and
negative block mapping and XCC stripes across grouped record boundaries.
The late-mapping grid probes prefixes immediately around record boundaries
in groups with 17, 33, 65 and 129 records.

### Compare gfx1250 K1 transposing global loads

Build one generator per staging option using the same LLVM SDK, backend
optimization and LTO settings. The examples below start with the generic
gfx1250 LLVM configuration above. The transposing option gives WMMA its
B values directly from global memory for aligned full tiles. The profiler
checks the packed and external grouped routes against CPU GEMM before
counting executed instructions.

```bash
for stage in wide wide-transpose; do
  cmake -S . -B "build-gfx1250-k1-$stage" -DCMAKE_BUILD_TYPE=Release \
    -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
    -DTL_LLVM_CONFIG="$llvm_bin/llvm-config" -DTL_ENABLE_LLVM_LTO=OFF \
    -DTL_LLVM_GFX1250_K1_STAGING="$stage"
  cmake --build "build-gfx1250-k1-$stage" --target generator-llvm-ordinary --parallel
  for prefetch in 1 2; do
    python3 -B bench/gfx90a-k1.py --target gfx1250 --build-only \
      --generator "build-gfx1250-k1-$stage/generator-llvm-ordinary" --llvm-bin "$llvm_bin" \
      --prefetch "$prefetch" --staging "$stage" --generation-rounds 3 \
      --output "$run_dir/k1-$stage-p$prefetch"
  done
done
python3 -B bench/gfx1250-k1-profile.py \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  --profile wide-p1 "$run_dir/k1-wide-p1/verification.json" \
  --profile wide-p2 "$run_dir/k1-wide-p2/verification.json" \
  --profile transpose-p1 "$run_dir/k1-wide-transpose-p1/verification.json" \
  --profile transpose-p2 "$run_dir/k1-wide-transpose-p2/verification.json" \
  --baseline wide-p1 --output "$run_dir/k1-profile"
```

On gfx1250, use the same three aligned records as the rocJitsu profile.
The grouped benchmark compares both argument routes with CPU GEMM and
the installed hipBLASLt result before timing. Use `--skewed-records`
in a separate run to measure the nine-record holdout.

```bash
python3 -B bench/gfx90a-k1.py --target gfx1250 --rocm "$rocm" \
  --manifest "$run_dir/k1-profile/hardware-manifest.json" --aligned-records \
  --output "$run_dir/k1-gpu" --rounds 31 --warmups 5
```

[Transposing loads and rocJitsu results](results/gfx1250-k1-global-transpose-20261217/README.md)

Use `--tile-rows 32` and/or `--tile-columns 32` with gfx1250 K1 PGR1 or
PGR2 to compare grouped tile shapes using the same WMMA builders as K0.
The [grouped tile comparison](results/gfx1250-k1-wmma-tiles-20261217/README.md)
covers the packed and external routes and provides model and device commands.

### Compare gfx1250 K0 transposing global loads

Build the wide LDS control and the direct B profile with the same
prefetch and compiler settings. The direct profile uses the same
transposing B load builder as grouped K1. RocJitsu checks CPU GEMM
and counts the LDS, global memory and WMMA instructions.

```bash
python3 -B bench/gfx90a.py build --target gfx1250 --staging wide --staging wide-transpose \
  --matrix --backend-opt 1 --backend-opt 2 --output "$run_dir/gfx1250-k0-transpose"
python3 -B bench/gfx1250-k0-profile.py \
  --manifest "$run_dir/gfx1250-k0-transpose/manifest.json" \
  --rocjitsu-runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --rocjitsu-config "$rocjitsu_src/configs/gfx1250_mi455x.json" \
  --output "$run_dir/gfx1250-k0-transpose-profile"
```

The same manifest works with the gfx1250 hardware commands below.
See the [K0 transposing-load report](results/gfx1250-k0-global-transpose-20261217/README.md)
for the differences in memory instructions and register use.

To compare a shared B tile with per-wave global transpose, add
`--staging wide-lds-transpose` to the K0 build. For K1, pass the same staging
mode to CMake and the runner. The [LDS transpose report](results/gfx1250-lds-transpose-20261217/README.md)
compares both kernels and both grouped launch routes.

Add `--include-gfx1250-wave-fragments` to compare 32×32, 64×32, 32×64
and 64×64 K0 tiles at PGR1 and PGR2. The
[WMMA tile report](results/gfx1250-k0-wmma-grid-20261217/README.md)
shows how reusing A and B fragments changes the instruction count,
registers and LDS for each tile.

Use `--compare-masked-a` to include an LLVM masked-load variant for
A at M and K edges. The [masked load report](results/gfx1250-masked-operands-20261217/README.md)
shows where instruction counts improved and where the original version
remains the better control.

### Verify and time the gfx1250 row 246 parallel pairs

Each command compares the pinned row 246 main and converter with the LLVM
main and converter on the same inputs. The forced parallel launches below
have one batch. The catalog's Equality case `M32 N32 batch4096 K192` uses
tree reduction.

| Problem | Bench option | Splits per tile | GEMM groups | FP32 workspace | FP16 output | Converter suffix |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| M32 N32 K4096 | `--gfx1250-row246-parallel` | 8 | 8 | 32 KiB | 1,024 values | `PostGSU8_VW1` |
| M32 N32 K6144 | `--gfx1250-row246-parallel12` | 12 | 12 | 48 KiB | 1,024 values | `PostGSU16_VW1` |
| M32 N32 K8192 | `--gfx1250-row246-parallel16` | 16 | 16 | 64 KiB | 1,024 values | `PostGSU16_VW1` |
| M64 N64 K4096 | `--gfx1250-row246-parallel64` | 8 | 32 | 128 KiB | 4,096 values | `PostGSU8_VW4` |
| M32 N32 K4097 | `--gfx1250-row246-parallel-k4097` | 8 | 8 | 32 KiB | 1,024 values | `PostGSU8_VW1` |
| M32 N32 K6145 | `--gfx1250-row246-parallel12-k6145` | 12 | 12 | 48 KiB | 1,024 values | `PostGSU16_VW1` |
| M32 N32 K8193 | `--gfx1250-row246-parallel16-k8193` | 16 | 16 | 64 KiB | 1,024 values | `PostGSU16_VW1` |
| M32 N32 K8641 | `--gfx1250-row246-parallel17-k8641` | 17 | 17 | 68 KiB | 1,024 values | `PostGSU16_VW1` |

Use a HIP runtime and driver that enumerate a gfx1250 device. The runner
checks the architecture of visible device 0 and prints HIP driver and runtime
versions before loading any image. The 12-split launch passes 12 as the
actual split count to the PostGSU16 converter. The symbol suffix names
the unroll chunk. The K8641 profile emits a separate LLVM artifact
that accepts exactly 17 planes under the same launch ABI.

Start in the codegen directory with the pinned original-reference archive
and a generator built with the gfx1250 CMake recipe above. Pick the generator
for the device LTO mode you want to compare. The original pair comes from
TensileLite writer revision `e5f73a02845b4d3458fb4cf7c590de2e0357948c`
and Equality row 246 (`0uZr0wPdj0Ok`). The main image uses the LLVM 22
low-half operand spelling adjustments used in the CPU replay. The same pinned
converter image exports `Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1`,
`Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1`, and
`Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW4`.
Save this script as `compare-row246.sh` and run `bash compare-row246.sh`.

```bash
set -euo pipefail

# Set these to the selected ROCm installation and matching LLVM tools.
rocm=/opt/rocm
llvm_bin="$rocm/lib/llvm/bin"
gen=build-gfx1250/generator-llvm-ordinary
export LD_LIBRARY_PATH="$rocm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# The reference archive contains the two original images and their symbol/hash records.
tar -xzf gfx1250-row246-native-reference.tar.gz
(cd native-reference && sha256sum -c SHA256SUMS)
original_symbol=$(cat native-reference/row246-main.symbol)

out=$(mktemp -d)
c++ -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$rocm/include" bench/k0-bench.cpp -L"$rocm/lib" \
  -Wl,-rpath,"$rocm/lib" -lhipblaslt -lamdhip64 -o "$out/k0-bench"

compare_row246() {
  local profile=$1 bench_mode=$2 run_dir="$out/$1" stage
  mkdir -p "$run_dir"
  "$gen" --emit-config "$profile" --target gfx1250 --output "$run_dir/main.s" || return
  "$gen" --emit-converter "$profile" --target gfx1250 --output "$run_dir/converter.s" || return
  for stage in main converter; do
    "$llvm_bin/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj \
      "$run_dir/$stage.s" -o "$run_dir/$stage.o" || return
    "$llvm_bin/ld.lld" -shared --no-undefined "$run_dir/$stage.o" -o "$run_dir/$stage.hsaco" || return
  done
  local pair=(native-reference/row246-main.hsaco "$original_symbol"
              native-reference/row246-converter.hsaco "$run_dir/main.hsaco" "$run_dir/converter.hsaco")
  "$out/k0-bench" "$bench_mode" verify "${pair[@]}" &&
    "$out/k0-bench" "$bench_mode" time "${pair[@]}" 10 30 > "$run_dir/pairs.tsv"
}

compare_row246 k0-32x32-wmma32-static-parallel-kk --gfx1250-row246-parallel
compare_row246 k0-32x32-wmma32-static-parallel12-kk --gfx1250-row246-parallel12
compare_row246 k0-32x32-wmma32-static-parallel16-kk --gfx1250-row246-parallel16
compare_row246 k0-64x64-wmma32-static-parallel-kk --gfx1250-row246-parallel64
compare_row246 k0-96x32-wmma32-static-parallel-kk --gfx1250-row246-parallel96
compare_row246 k0-32x63-wmma32-static-parallel-kk --gfx1250-row246-parallel63
compare_row246 k0-63x33-wmma32-static-parallel-kk --gfx1250-row246-parallel63x33
compare_row246 k0-32x32-wmma32-static-parallel-k4097-kk --gfx1250-row246-parallel-k4097
compare_row246 k0-32x32-wmma32-static-parallel12-k6145-kk --gfx1250-row246-parallel12-k6145
compare_row246 k0-32x32-wmma32-static-parallel16-k8193-kk --gfx1250-row246-parallel16-k8193
compare_row246 k0-32x32-wmma32-static-parallel17-k8641-kk --gfx1250-row246-parallel17-k8641
```

The two expected original SHA-256 values are
`870e6eccab357e1f05d99f5c2a8b75c19d8176565c755951962a60af77e50812`
for the main and
`07661366263396fc9c688df4d4e9d14d447ad0098b41809eceedae9ea65e5b77`
for the converter.

Both arms reuse the same A, B and C addresses, 216-byte GEMM packet and
128-byte explicit converter packet for each problem. The verification compares
all FP32 workspace values, requires D to retain its canary after GEMM, then
compares every FP16 D value and checks the workspace again after conversion. Every
comparison checks the leading and trailing guards. Timed rounds alternate
which arm goes first. Each `row246_sample` records the round, position, arm,
and microseconds for GEMM plus conversion on the same stream. Transfers and
initialization precede the timing events. Samples are printed after both arms
pass the post-timing correctness checks. Compare times within the same round.

Each tail case runs four A/B leading-stride pairs in elements. The
K4097 case combines 4,097 and 4,160. K6145 combines 6,145 and 6,208.
K8193 combines 8,193 and 8,256. K8641 combines 8,641 and 8,704.
The runner loads each image once and verifies the dense pair, padded
pair and both mixed pairs. Each `row246_strides` header applies to the
following problem, correctness and sample records. Warmup and round
counts apply separately to each pair. The runner prints samples after
all four pairs pass. Compare the two arms within a stride pair and round.

The strict HIP build and CPU replay cover the tail cases with LTO
on and off. The row is supplied explicitly for these comparisons.
Device execution and timing await a gfx1250 GPU.

### Prepare gfx1250 images for a hardware comparison

From the standalone generator directory, build up to 48 K0 profiles
with the pinned LLVM tools. The build records hashes for the assembly,
object and linked image and verifies repeated generation.

```bash
python3 -B bench/gfx90a.py build --target gfx1250 \
  --llvm-bin "$llvm_bin" --llvm-config "$llvm_config" --compiler "$host_cxx" \
  --output "$run_dir/gfx1250-k0-images" --staging scalar --staging wide-a \
  --staging wide-b --staging wide \
  --matrix --backend-opt 1 --backend-opt 2 --generation-rounds 31
python3 -B bench/gfx90a-k1.py --target gfx1250 --generator "$gen" \
  --llvm-bin "$llvm_bin" --output "$run_dir/gfx1250-k1-image" --build-only
```

Use `--prefetch 0 --lto on --lto off` in place of `--matrix` to build
the 16 prefetch-0 profiles, or repeat `--prefetch` to select other levels.

On hardware, `gpu_rocm` must point to a runtime and hipBLASLt installation
that enumerate the gfx1250 device. On that machine, verify CPU GEMM and
the installed hipBLASLt result before timing. Remove `--cpu-only` from
the split-K command only when a matching installed reference is available
for those cases.

```bash
python3 -B bench/gfx90a.py verify --rocm "$gpu_rocm" --compiler "$host_cxx" \
  --manifest "$run_dir/gfx1250-k0-images/manifest.json" \
  --output "$run_dir/gfx1250-k0-verify"
python3 -B bench/gfx90a.py verify --rocm "$gpu_rocm" --compiler "$host_cxx" \
  --manifest "$run_dir/gfx1250-k0-images/manifest.json" \
  --split-workspace --conversion-image "$original_gfx1250_helpers" --cpu-only \
  --output "$run_dir/gfx1250-k0-split-verify"
python3 -B bench/gfx90a-k1.py --target gfx1250 --generator "$gen" \
  --llvm-bin "$llvm_bin" --rocm "$gpu_rocm" --compiler "$host_cxx" \
  --skewed-records --output "$run_dir/gfx1250-k1-verify"
```

After verification, run K0 with `run` in place of `verify`, a new output
directory, and `--time-hipblaslt --rounds 31 --warmups 5`. For K1, use a
new output directory and add `--rounds 31 --warmups 5`. Both runners
check outputs again before timing.

The [full-block addressing comparison](results/llvm-coverage-20261219/gfx1250-k0-full-block-address-device.md)
builds matched stock and candidate wide PGR2 images for each device LTO setting.

The staging report lists the LDS and register costs, rocJitsu results and
commands to replay the extended CPU checks.
[gfx1250 LLVM staging and correctness](results/gfx1250-llvm-staging-20261217/README.md)

The prefetch report shows which reads remain pending across WMMA, the
register cost and the prefetch-specific checks.
[gfx1250 K0 LLVM prefetch](results/gfx1250-llvm-prefetch-20261217/README.md)

The grouped prefetch report shows the shared K0/K1 builder, the different
B loads and the rocJitsu results for both grouped routes.
[gfx1250 grouped K1 prefetch](results/gfx1250-k1-prefetch-20261217/README.md)
