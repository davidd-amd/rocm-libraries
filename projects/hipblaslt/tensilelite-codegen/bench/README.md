# Compare scalar and wide K0 on gfx90a

Build both variants from the same K0 request with two-block prefetch. The build
changes only the wide staging flag and checks both linked code objects against
K0’s host launch layout. Verify all GPU outputs before timing either variant.

The verifier runs the installed hipBLASLt solution and loads the LLVM code
objects directly through HIP. The timing table compares scalar and wide LLVM
K0 after verification.

## Prerequisites

Use a Linux machine with a gfx90a device visible to HIP, the installed hipBLASLt
solution library for that device, the HIP and hipBLASLt headers and linkable
`libamdhip64.so` and `libhipblaslt.so`, a C++20 host compiler, CMake 3.20 or
newer, and Python 3.10 or newer. The build uses the ROCm LLVM development SDK with
`llvm-config`, AMDGPU and LTO libraries, and the matching compiler and linker.
ROCm 7.2.4 with LLVM 22 is the tested SDK.

The commands assume `/opt/rocm` or an existing `ROCM_PATH`. If your LLVM
tools are in a separate directory, pass `--llvm-bin /path/to/bin` to the build
command. Use `--llvm-config /path/to/llvm-config` if it lives separately.

## Get the branch and build both images

```sh
git clone --depth 1 --single-branch --branch codex/tensilelite-llvm-codegen \
  https://github.com/davidd-amd/rocm-libraries.git rocm-libraries-k0
cd rocm-libraries-k0

rocm="${ROCM_PATH:-/opt/rocm}"
runner=projects/hipblaslt/tensilelite-codegen/bench/gfx90a.py
run_dir="$(mktemp -d "$PWD/k0-gfx90a.XXXXXX")"
python3 -B "$runner" build --rocm "$rocm" --output "$run_dir/images"
```

In an existing checkout of this branch, update it with
`git pull --ff-only https://github.com/davidd-amd/rocm-libraries.git codex/tensilelite-llvm-codegen`,
then run the commands from `rocm=…` onward.

The build writes `scalar.hsaco`, `wide.hsaco`, their assembly and object files,
and `manifest.json` under `"$run_dir/images"`. Both variants use full device
LTO. The wide build includes the guarded scalar fallback.

## Verify correctness first

For each workload the runner requests the first heuristic solution from the
installed hipBLASLt library with a 128 MiB workspace limit. It calls
`hipblasLtMatmul` with the same FP16 inputs, FP32 outputs, leading dimensions,
batch strides, alpha and beta as the LLVM launches. A and B use transpose
descriptors so hipBLASLt reads the existing row-major buffers.
[hipBLASLt API](https://rocm.docs.amd.com/projects/hipBLASLt/en/docs-7.2.4/reference/api-reference.html)

The installed result has to match the independent CPU GEMM. Scalar and wide
then have to match the installed output exactly, including untouched padding.
The 15 workloads cover aligned tiles, edges, K tails, misaligned inputs,
strided batches, and active beta.

Use `--device` to select the gfx90a HIP device index.

```sh
python3 -B "$runner" verify --rocm "$rocm" \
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
python3 -B "$runner" run --rocm "$rocm" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/smoke" \
  --device 0 --warmups 5 --rounds 31 \
  --case one-tile --case aligned --case odd-a-stride --case k-tail
```

Run all 15 built-in workloads with more samples using the same code objects.

```sh
python3 -B "$runner" run --rocm "$rocm" \
  --manifest "$run_dir/images/manifest.json" --output "$run_dir/full" \
  --device 0 --warmups 10 --rounds 101
```

## Read the result

- **Correctness.** The timing run checks its outputs again after each workload.
  The results table appears after all timed checks pass. A failed comparison
  produces an error for that workload and a nonzero exit.
- **Timing.** The table shows median GPU time in microseconds and the median
  paired change for wide relative to scalar. A negative change favors wide.
  The runner shuffles the launch order and also times the same scalar image
  under a second label to measure noise. Setup and copies take place outside
  the timed launches. [HIP event timing](https://rocm.docs.amd.com/projects/HIP/en/docs-7.2.3/doxygen/html/group___execution.html)
- **Decision.** “Wide faster” or “wide slower” means the middle half of paired
  results cleared the same-image range and zero in that run. Repeat with a new
  output directory before choosing a default. “Inconclusive” means the
  measured separation was insufficient. Review aligned and fallback cases
  individually.

Each run saves `results.json` and a raw `.tsv` per workload. The JSON contains
the correctness failures, timing quartiles, same-image comparison, and device
and runtime info. The runner checks the image hashes before loading either image.
