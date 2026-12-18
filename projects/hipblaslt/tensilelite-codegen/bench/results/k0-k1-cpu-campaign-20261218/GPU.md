# Run the CPU-verified K0 and K1 shortlists on a GPU

Build the selected images with the pinned LLVM toolchain, then check them
against CPU GEMM and the installed hipBLASLt on the matching GPU. Time only
the profiles whose device correctness passes. The same-image repeat in
each timing run shows how much variation to expect from repeated launches.

| Device | Images | K0 first comparisons | K1 first comparisons |
| --- | ---: | --- | --- |
| gfx90a | 20 K0 + 4 K1 | One-operand and both-operand staging, lookahead, aligned K tail, compact LDS, emitted early/alternating schedules, 32-bit direct LDS | O1/O2 × device LTO, both grouped routes |
| gfx950 | 10 K0 + 4 K1 | 32×64 and 64×64 controls, separate K tail, transposed B, register/direct/interleaved LDS, 128×128 and 256×128 | O1/O2 × device LTO, both grouped routes |
| gfx1250 | 11 K0 + 10 K1 | Scalar, both-wide, global and LDS transpose, prefetch and 64×64 fragment reuse | 16×16 and larger tiles with global/LDS transpose, both grouped routes and the skewed holdout |

## CPU build setup

```bash
git clone --branch codex/tensilelite-llvm-codegen --single-branch \
  https://github.com/davidd-amd/rocm-libraries.git tensilelite-llvm
cd tensilelite-llvm/projects/hipblaslt/tensilelite-codegen

# SDK used for generating and assembling these images.
export ROCM_PATH=/opt/rocm-7.2.4
export CXX=/usr/bin/clang++-20
export LLVM_BIN="$ROCM_PATH/lib/llvm/bin"
export LLVM_CONFIG="$LLVM_BIN/llvm-config"
"$CXX" --version | head -n 1
"$LLVM_CONFIG" --version
"$LLVM_BIN/clang" --version | head -n 1
out=$(mktemp -d /tmp/tensilelite-shortlists.XXXXXX)

build_k0() {
  local group=$1
  shift
  python3 -B bench/gfx90a.py build --target "$target" --output "$out/$group-all" \
    --llvm-bin "$LLVM_BIN" --llvm-config "$LLVM_CONFIG" \
    --build-dir "$out/$target-builds" --jobs 4 --generation-rounds 5 "$@"
}
select_images() {
  local group=$1
  local baseline=$2
  shift 2
  local -a profiles=(--profile "$baseline")
  for profile in "$@"; do profiles+=(--profile "$profile"); done
  python3 -B bench/select-gpu-profiles.py --manifest "$out/$group-all/manifest.json" \
    --output "$out/$group" --baseline "$baseline" "${profiles[@]}"
}
build_k1() {
  local group=$1
  shift
  python3 -B bench/k1-build-matrix.py --target "$target" --output "$out/$group-all" \
    --llvm-bin "$LLVM_BIN" --llvm-config "$LLVM_CONFIG" \
    --build-dir "$out/k1-builds" --jobs 4 --generation-rounds 5 "$@"
}
```

Each prepared directory has an independent manifest and all the code
objects it references. In addition to the exact HSACO hashes, the manifest
keeps the requested kernel settings, assembly/object hashes and compilation
measurements. If preparing images on a separate CPU host, copy the entire
selected directory to the GPU host.

The reference build uses AMD LLVM 22.0.0git at
`f58b06dce1f9c15707c5f808fd002e18c2accf7e` and Ubuntu Clang 20.1.2.
Use the pinned host compiler for the reference hashes. GCC can emit
different IR with the same AMD LLVM SDK.
[Host-compiler comparison](README.md#why-the-gpu-recipe-pins-the-host-compiler)

The checksums identify the exact CPU-verified code objects. The proof table
matches each shortlist image to the CPU result for its assembly, object
and linked bytes. [Checksums](GPU-SHA256SUMS) · [Proof by image](GPU-VERIFICATION.tsv)

## gfx90a images

```bash
target=gfx90a
build_k0 gfx90a-k0 --staging scalar --staging wide --staging wide-a --staging wide-b \
  --prefetch 0 --prefetch 1 --prefetch 2 --lto off \
  --compare-early-publish --compare-alternating --keep-observed-schedules \
  --compare-wide-k-tail --compare-compact-lds
select_images gfx90a-k0 wide-p1-lto-off \
  scalar-p1-lto-off wide-a-p1-lto-off wide-b-p1-lto-off \
  wide-p0-lto-off wide-p2-lto-off wide-p1-lto-off-wide-k-tail \
  wide-p1-lto-off-compact-lds wide-p2-lto-off-early-publish wide-p2-lto-off-alternating-publish

build_k0 gfx90a-k0-o1 --staging wide --prefetch 2 --lto off --backend-opt 1 \
  --compare-early-publish --compare-alternating --keep-observed-schedules --compare-compact-lds
select_images gfx90a-k0-o1 wide-p2-lto-off-backend-o1-compact-lds \
  wide-p2-lto-off-backend-o1 wide-p2-lto-off-backend-o1-early-publish \
  wide-p2-lto-off-backend-o1-alternating-publish \
  wide-p2-lto-off-backend-o1-early-publish-compact-lds \
  wide-p2-lto-off-backend-o1-alternating-publish-compact-lds

build_k0 gfx90a-k0-direct --staging wide --prefetch 0 --prefetch 1 --lto off \
  --lds-copy register32 --lds-copy direct32
select_images gfx90a-k0-direct wide-p0-lto-off-lds-register32 \
  wide-p0-lto-off-lds-direct32 wide-p1-lto-off-lds-register32 wide-p1-lto-off-lds-direct32

build_k1 gfx90a-k1
select_images gfx90a-k1 o2-lto-off o2-lto-on o1-lto-off o1-lto-on
```

The manifest's `schedule_status` distinguishes the requested schedule from
the actual schedule LLVM emitted. The `observed` profiles still pass linked
launch checks and must pass the same numerical verification as the others.

## gfx950 images

```bash
target=gfx950
build_k0 gfx950-k0 --staging wide --prefetch 1 --prefetch 2 --lto off \
  --include-32x64-mfma32 --include-multifragment --include-large-tiles --include-256-tiles \
  --lds-b-read transpose --lds-tail separate \
  --lds-copy register128 --lds-copy direct128 --lds-copy interleaved128
select_images gfx950-k0 wide-p1-lto-off-64x64-256-mfma32-b-read-transpose \
  wide-p1-lto-off wide-p1-lto-off-32x64-256-mfma32-b-read-transpose \
  wide-p1-lto-off-64x64-256-mfma32-b-read-transpose-lds-register128 \
  wide-p1-lto-off-64x64-256-mfma32-b-read-transpose-lds-direct128 \
  wide-p1-lto-off-64x64-256-mfma32-b-read-transpose-lds-interleaved128 \
  wide-p2-lto-off-64x64-256-mfma32-b-read-transpose \
  wide-p2-lto-off-64x64-256-mfma32-tail-separate-b-read-transpose \
  wide-p1-lto-off-128x128-512-mfma32-b-read-transpose-lds-direct128 \
  wide-p1-lto-off-256x128-512-mfma32-b-read-transpose-lds-direct128

build_k1 gfx950-k1
select_images gfx950-k1 o2-lto-off o2-lto-on o1-lto-off o1-lto-on
```

Time MI350X and MI355X separately. Earlier MI355X results favored the 64×64
PGR1 geometry on 4096³ among the LLVM images tested. The larger tiles and
direct-to-LDS layouts change workgroup count, LDS and registers together.
The aligned, tail and edge cases help distinguish the effects.
[Earlier MI355X comparison](../gfx950-k0-wave-fragments-hardware-20261217/README.md)

## gfx1250 images

```bash
target=gfx1250
build_k0 gfx1250-k0 --staging scalar --staging wide --staging wide-transpose \
  --staging wide-lds-transpose --prefetch 0 --prefetch 1 --prefetch 2 --lto off \
  --include-gfx1250-wave-fragments --compare-masked-a
select_images gfx1250-k0 wide-transpose-p1-lto-off \
  scalar-p0-lto-off wide-p1-lto-off wide-p2-lto-off wide-lds-transpose-p1-lto-off \
  wide-transpose-p1-lto-off-64x64-wmma32 wide-transpose-p2-lto-off-64x64-wmma32 \
  wide-transpose-p1-lto-off-masked-a-64x64-wmma32 \
  wide-lds-transpose-p1-lto-off-64x64-wmma32 \
  wide-lds-transpose-p2-lto-off-64x64-wmma32 \
  wide-lds-transpose-p1-lto-off-masked-a-64x64-wmma32

build_k1 gfx1250-k1 --backend-opt 2 --lto off --staging scalar --staging wide \
  --staging wide-transpose --staging wide-lds-transpose \
  --prefetch 0 --prefetch 1 --prefetch 2 --tile 16x16 --tile 32x16 --tile 32x32
select_images gfx1250-k1 wide-transpose-16x16-p1-o2-lto-off \
  scalar-16x16-p0-o2-lto-off wide-16x16-p1-o2-lto-off \
  wide-transpose-16x16-p2-o2-lto-off wide-lds-transpose-16x16-p1-o2-lto-off \
  scalar-32x32-p1-o2-lto-off wide-transpose-32x16-p1-o2-lto-off \
  wide-transpose-32x32-p1-o2-lto-off \
  wide-lds-transpose-32x32-p1-o2-lto-off wide-lds-transpose-32x32-p2-o2-lto-off
```

Use the same K1 image set on aligned, skewed and 129-record inputs. Each
tile shape uses a matching launch grid. The modeled count advantage of
32×32 on the skewed workload comes with higher register use. Use GPU
results to rank it against 16×16 and 32×16.

## GPU correctness and timing

Run from the same source checkout. Point `ROCM_PATH` at the installed
runtime, compiler tools, development headers and hipBLASLt catalog for this
device. gfx1250 requires a runtime and library catalog supporting gfx1250.
Keep `target` and `out` from the build, or set them to the GPU and copied
run directory. Each command chooses device 0 unless `HIP_DEVICE` is set.

Check the images before loading them. The runs below also stop before
launching if this check fails.

```bash
checksums="$PWD/bench/results/k0-k1-cpu-campaign-20261218/GPU-SHA256SUMS"
check_images() (
  set -o pipefail
  awk -v target="$target" 'index($2, target "-") == 1 {print; found=1}
    END {if (!found) exit 1}' "$checksums" |
    (cd "$out" && sha256sum --check --quiet -)
)
check_images
```

```bash
device=${HIP_DEVICE:-0}
stage=screen
run_k0() {
  check_images || return
  local group=$1
  local manifest="$out/$group/manifest.json"
  python3 -B bench/gfx90a.py verify --device "$device" --manifest "$manifest" \
    --prefetch-fixtures --output "$out/$group-prefetch-verify-$stage" &&
  python3 -B bench/gfx90a.py verify --device "$device" --manifest "$manifest" \
    --output "$out/$group-verify-$stage" &&
  python3 -B bench/gpu-run.py k0 "$stage" --device "$device" --manifest "$manifest" \
    --output "$out/$group-$stage"
}
run_k0 "$target-k0"

if [[ $target == gfx90a ]]; then
  run_k0 gfx90a-k0-o1
  run_k0 gfx90a-k0-direct
fi

k1="$out/$target-k1/manifest.json"
run_k1() {
  check_images || return
  python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
    --manifest "$k1" --rounds 0 --output "$out/$target-k1-verify-$stage" &&
  python3 -B bench/gpu-run.py k1 "$stage" --device "$device" --manifest "$k1" \
    --output "$out/$target-k1-$stage"
}
run_k1

run_k1_fixture() {
  check_images || return
  local fixture=$1
  python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
    --manifest "$k1" "--$fixture-records" --rounds 0 \
    --output "$out/$target-k1-$fixture-verify" &&
  python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
    --manifest "$k1" "--$fixture-records" --warmups 10 --rounds 101 \
    --output "$out/$target-k1-$fixture"
}
run_k1_fixture skewed

if [[ $target == gfx1250 ]]; then
  run_k1_fixture aligned
  run_k1_fixture late
fi
```

`screen` uses 31 GPU timing repetitions. Confirm on the same device in
a separate session with 101 repetitions. Confirmation times all 15 K0
workloads. The skewed, aligned and late K1 fixture commands already use
101 repetitions.

```bash
stage=confirm
run_k0 "$target-k0"
if [[ $target == gfx90a ]]; then
  run_k0 gfx90a-k0-o1
  run_k0 gfx90a-k0-direct
fi
run_k1

compare_runs() {
  local kernel=$1 group=$2
  python3 -B bench/gpu-tradeoff.py "$kernel" --manifest "$out/$group/manifest.json" \
    --screen "$out/$group-screen" --confirm "$out/$group-confirm" \
    > "$out/$group-tradeoff.jsonl"
}
compare_runs k0 "$target-k0"
if [[ $target == gfx90a ]]; then
  compare_runs k0 gfx90a-k0-o1
  compare_runs k0 gfx90a-k0-direct
fi
compare_runs k1 "$target-k1"
```

The trade-off report checks both runs against the exact image hashes and
uses the unchanged-image repeat to judge the size of a runtime change. The
build commands above take five CPU generation samples. To confirm the
generation cost on an idle CPU host, rebuild with `--generation-rounds 31`
and pass the new manifest to `gpu-tradeoff.py --generation-manifest`. The
report only accepts CPU samples for the same code-object bytes.

Keep the original manifest, `verification.json`, `results.json` where present,
and raw TSVs in the private run directory. Publish relative comparisons
with the selected algorithm, code-object hashes, and correctness status.
If the installed catalog has no solution for a fixture, record
the error and the installed library version. To check the LLVM images
against CPU GEMM on the device for an unsupported grouped fixture, set
`fixture` to `skewed`, `aligned`, or `late` and run:

```bash
fixture=skewed
check_images &&
python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
  --manifest "$k1" "--$fixture-records" --cpu-only --rounds 0 \
  --output "$out/$target-k1-$fixture-cpu-reference-verify"
```
