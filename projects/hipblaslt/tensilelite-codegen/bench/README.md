# K0 and K1 on gfx90a

Build both variants from the same K0 request with two-block prefetch. The build
changes only the wide staging flag and checks both linked code objects against
K0’s host launch layout. Verify all GPU outputs before timing either variant.

The verifier runs the installed hipBLASLt solution and loads the LLVM code
objects directly through HIP. Start with the scalar and wide K0 pair, or use
the matrix below to build additional combinations. Grouped K1 has its own
runner and compares against the installed grouped solution.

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

Check which tools will be used before building. `clang++-20 -v` reports the
selected GCC installation. The offline build selected GCC 14.

```sh
rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
host_cxx=/usr/bin/clang++-20
llvm_bin="$rocm/lib/llvm/bin"
"$host_cxx" --version
"$host_cxx" -v -E -x c++ /dev/null >/dev/null
"$llvm_bin/clang++" --version
"$llvm_bin/llvm-config" --version
"$llvm_bin/llvm-mc" --version
"$llvm_bin/ld.lld" --version
cmake --version
ld --version
python3 --version
"$rocm/bin/rocminfo" | grep -m 1 gfx90a
```

Use `--llvm-bin /path/to/bin` when the ROCm tools live in a separate directory
and `--llvm-config /path/to/llvm-config` when the development package is
installed separately.

## Get the branch and build both images

```sh
git clone --depth 1 --single-branch --branch codex/tensilelite-llvm-codegen \
  https://github.com/davidd-amd/rocm-libraries.git rocm-libraries-k0
cd rocm-libraries-k0

rocm="${ROCM_PATH:-/opt/rocm-7.2.4}"
host_cxx=/usr/bin/clang++-20
runner=projects/hipblaslt/tensilelite-codegen/bench/gfx90a.py
run_dir="$(mktemp -d "$PWD/k0-gfx90a.XXXXXX")"
python3 -B "$runner" build --rocm "$rocm" --compiler "$host_cxx" \
  --output "$run_dir/images"
```

In an existing checkout of this branch, update it with
`git pull --ff-only https://github.com/davidd-amd/rocm-libraries.git codex/tensilelite-llvm-codegen`,
then run the commands from `rocm=…` onward.

The build writes `scalar.hsaco`, `wide.hsaco`, their assembly and object files,
and `manifest.json` under `"$run_dir/images"`. Both variants use full device
LTO. The wide build includes the guarded scalar fallback.

## Build the K0 experiment matrix

| Setting | Values |
| --- | --- |
| Operand staging | Scalar, both wide, A-only wide, B-only wide |
| Global read prefetch | 0, 1, or 2 blocks |
| Device lowering | Full LTO with a separate tile-count helper, or per-module optimization with the helper in the module |
| AMDGPU backend optimization | Level 2 by default, level 1 for comparison. LLVM IR optimization stays at level 2. |

`build --matrix` generates 12 scalar and both-wide combinations. Select all
four staging modes to generate 24 images.

```sh
python3 -B "$runner" build --rocm "$rocm" --compiler "$host_cxx" \
  --output "$run_dir/matrix" --matrix \
  --staging scalar --staging wide --staging wide-a --staging wide-b
```

Add `--backend-opt 2 --backend-opt 1` to build all 48 combinations. Use
repeatable `--staging`, `--prefetch`, `--lto`, and `--backend-opt` to build a
smaller set. Omit `--matrix` when choosing individual prefetch or LTO values.
The build checks the linked target, exports and argument layout.
The manifest records versions and paths for the tools used and hashes of each
generator, assembly, object and linked image.

Use `"$run_dir/matrix/manifest.json"` with the verification and timing commands
below. Timing prefers the scalar image with prefetch 2, full device LTO and
backend level 2 when that image is available. Use `--baseline PROFILE` to choose
another generated baseline listed in the manifest.

## Verify correctness first

For each workload the runner requests the first heuristic solution from the
installed hipBLASLt library with a 128 MiB workspace limit. It calls
`hipblasLtMatmul` with the same FP16 inputs, FP32 outputs, leading dimensions,
batch strides, alpha and beta as the LLVM launches. A and B use transpose
descriptors so hipBLASLt reads the existing row-major buffers.
[hipBLASLt API](https://rocm.docs.amd.com/projects/hipBLASLt/en/docs-7.2.4/reference/api-reference.html)

The installed result has to match the independent CPU GEMM. Every built
variant then has to match the installed output exactly, including untouched padding.
The 15 workloads cover aligned tiles, edges, K tails, misaligned inputs,
strided batches, and active beta.

Use `--device` to select the gfx90a HIP device index.

```sh
python3 -B "$runner" verify --rocm "$rocm" --compiler "$host_cxx" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/verify" \
  --device 0
```

A successful untimed run reports 15 passes and writes `verification.json` plus
one `.check.tsv` per workload. The logs record the installed library version
and revision, chosen algorithm index, solution and kernel names, and
workspace. A failed check exits nonzero and identifies the failing workload.
An output mismatch includes the slot and both values.

## Time the verified images

Run this after correctness passes. The timing command repeats the entire
hipBLASLt and CPU comparison on the same images and device before it starts any timer.
Start with one tile, a full aligned grid, an odd stride and a K tail.

```sh
python3 -B "$runner" run --rocm "$rocm" --compiler "$host_cxx" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/smoke" \
  --device 0 --warmups 5 --rounds 31 \
  --case one-tile --case aligned --case odd-a-stride --case k-tail
```

Run all 15 built-in workloads with more samples using the same code objects.

```sh
python3 -B "$runner" run --rocm "$rocm" --compiler "$host_cxx" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/full" \
  --device 0 --warmups 10 --rounds 101
```

Add `--time-hipblaslt` to include the installed hipBLASLt solution in each
timing round. This mode records HIP events around the whole dispatch on the
same stream for every profile. The runner checks that hipBLASLt selected the
same solution during verification and timing.

## Read the result

- **Correctness.** The timing run checks its outputs again after each workload.
  The results table appears after all timed checks pass. A failed comparison
  produces an error for that workload and a nonzero exit.
- **Timing.** The table shows median GPU time in microseconds and the median
  paired change for each profile relative to the baseline. A negative change
  means the profile took less time. The runner shuffles launch order and also
  times the baseline image under a second label to measure noise. Setup and copies take place outside
  the timed launches. [HIP event timing](https://rocm.docs.amd.com/projects/HIP/en/docs-7.2.3/doxygen/html/group___execution.html)
- **Decision.** “Wide faster” or “wide slower” means the middle half of paired
  results cleared the same-image range and zero in that run. Repeat with a new
  output directory before choosing a default. “Inconclusive” means the
  measured separation was insufficient. Review aligned and fallback cases
  individually.

Each run saves `results.json` and a raw `.tsv` per workload. The JSON contains
the correctness failures, timing quartiles, same-image comparison, and device
and runtime info. The runner checks every image hash before loading it.

## Compare settings and their interactions

Run the analyzer against a successful timing directory. It matches the raw
samples to the correctness records, then compares two settings from the same
round while holding the other settings fixed. It also reports how changing
two settings together affects time. The same-image samples show the variation
observed in that run.

```sh
python3 -B projects/hipblaslt/tensilelite-codegen/bench/analyze-gfx90a-k0.py \
  --manifest "$run_dir/matrix/manifest.json" --run-dir "$run_dir/full" \
  --case aligned --sort effect --limit 12
```

Use the same manifest for the timing and analysis commands. Add
`--by-context` to see each combination of the held-constant settings, or use
`--format tsv` to export the comparisons.

## Verify grouped K1

Use a generator built by the K0 setup. The K1 runner builds a gfx90a code object,
checks its linked launch metadata, then runs three grouped GEMM problems in one
launch. It compares both LLVM argument routes, packed and external, with the
installed hipBLASLt grouped solution and an independent CPU GEMM.

```sh
k1_runner=projects/hipblaslt/tensilelite-codegen/bench/gfx90a-k1.py
python3 -B "$k1_runner" --rocm "$rocm" --compiler "$host_cxx" --device 0 \
  --generator "$run_dir/images/build/scalar/generator-llvm-ordinary" \
  --output "$run_dir/k1-verify"
```

The output directory contains the assembly, linked image, GPU check log and
`verification.json`. Pass `--build-only` on a CPU machine to generate and
check the linked image and record that device verification is pending.

To time grouped K1, repeat the command with a new output directory and add
`--rounds 33 --warmups 5`. The runner repeats the correctness checks before
timing. HIP events cover one grouped dispatch on the same stream for installed
hipBLASLt and for each LLVM argument route. The TSV records each sample in
microseconds. The JSON gives medians, quartiles and paired changes. The event
interval starts after compilation and input copies.
