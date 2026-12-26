# K0 and K1 GPU campaign

Use this README to track the device runs and link completed results. The
[GPU runbook](../k0-k1-cpu-campaign-20261218/GPU.md) has the pinned build
commands, image checksums, correctness steps and timing commands.

The [gfx950 Stream-K catalog correctness run](../llvm-coverage-20261219/gfx950-stream-k-device.md)
compares rows 31, 111, 166, 170, 175, and 181 with their pinned original
hipBLASLt writer images on a gfx950 device. The same fixtures passed CPU
replay for the writer and both LLVM LTO builds. The device results are pending.

The [gfx942 row 119 device check](../llvm-coverage-20261219/gfx942-k0-split-row119.md#verify-on-a-gfx942-device)
compares both FP32 workspace planes and final FP16 D using the original
PostGSU2 converter. The same five workloads passed CPU replay with both
device LTO settings. Hardware results are pending.

The [MI210 grouped A-free DepthU64 check](../llvm-coverage-20261219/gfx90a-k1-a-free-depth64.md#verify-on-a-gfx90a-device)
covers HSS and HHS rows 86 and 90 using packed and external arguments.
The exact writer and both LLVM LTO modes passed CPU replay. Hardware
results for these four rows are pending.

The compact grouped device checks cover [gfx90a row 2](../llvm-coverage-20261219/gfx90a-k1-compact.md#verify-on-a-gfx90a-device)
and [gfx942 row 4](../llvm-coverage-20261219/gfx942-k1-compact.md#verify-row-4-on-a-gfx942-device)
with external and packed arguments. The [gfx942 four-plane HHS checks](../llvm-coverage-20261219/gfx942-hhs-rows303-95.md#verify-on-gfx942-hardware)
and [BBS check](../llvm-coverage-20261219/gfx942-bbs-row32.md#verify-on-a-gfx942-device)
compare split-K workspace and final D with the original writer and converter.
Both LTO builds passed CPU replay. Device results are pending.

The [typed gfx950 Stream-K check](../llvm-coverage-20261219/gfx950-stream-k-typed-device.md)
covers FP16-output HHS rows 161 and 174 and BF16-input BSS row 162.
The pinned originals and both LTO builds passed CPU replay and all 24
device correctness checks on MI350X. A separate typed timing profile is
still needed.

The [gfx942 K1 staging check](../llvm-coverage-20261219/gfx942-k1-register128-device.md)
compares the original writer, the scalar LLVM kernel and the guarded
128-bit LLVM variant. Each arm must pass both launch routes before timing.
Hardware results are pending.

The [MI210 grouped staging check](../llvm-coverage-20261219/gfx90a-k1-register128-device.md)
compares the pinned writer, LLVM scalar and LLVM A-wide on the same
allocations and both grouped routes before collecting timings. The
[five-arm MI210 recipe](../llvm-coverage-20261219/gfx90a-k1-five-device.md)
adds the B-only and A+B staging choices to the same comparison. The
[gfx950 K-contiguous B checks](../llvm-coverage-20261219/gfx950-stream-k-layout-device.md)
cover rows 158 and 169. GPU results are pending.

The [gfx950 row 165 workspace check](../llvm-coverage-20261219/gfx950-stream-k-hhs-workspace-device.md)
compares the pinned writer with LLVM's scalar and vector workspace paths.
Both alignment cases must pass before any aligned timing samples. The MI210
five-arm recipe also accepts prefetch 1 and records each prefetch depth
in its own cohort.

The [gfx942 four-arm staging recipe](../llvm-coverage-20261219/gfx942-k1-four-device.md)
adds a B-only comparison to the same grouped test. The
[gfx950 row 165 quad-permute recipe](../llvm-coverage-20261219/gfx950-stream-k-hhs-workspace-quad.md)
compares both vector workspace implementations with the scalar and
native controls. Both recipes verify correctness before timing.

| Device | Images | Status | Next device run |
| --- | ---: | --- | --- |
| MI210 · gfx90a | 20 K0 + 4 K1 | Correctness and timing complete for the original shortlist | Repeat K0 tail and grouped K1 skewed cases with the focused controls. [Verify the new variants](#verify-the-new-mi210-variants-before-timing) · [Time the verified variants](#time-the-verified-mi210-variants) |
| MI350X · gfx950 | 10 K0 + 4 K1 | K0 and standard K1 passed on device. Skewed K1 passed against CPU GEMM. | Split-accumulator repeat was inconclusive at both sample sizes. [Alola results](#gfx950-results-on-alola) |
| MI355X · gfx950 | 10 K0 + 4 K1 | K0 and standard K1 passed on device. Skewed K1 passed against CPU GEMM. | Compare the verified results. [Alola results](#gfx950-results-on-alola) |
| gfx1250 | 11 K0 + 10 K1 | CPU-verified images ready. Device and compatible ROCm catalog needed. | Verify K0 and both K1 launch routes, then time the shortlist, including the aligned, skewed and 129-record K1 cases. [Run the bundle](#run-gfx950-or-gfx1250-with-prebuilt-images) |

## MI210 results

All 24 gfx90a shortlist images passed device correctness on a local
AMD Instinct MI210. The 20 K0 images passed five prefetch fixtures
and the 15 GEMM workloads against CPU GEMM and the installed
hipBLASLt, including output padding. All four grouped K1 images
passed packed and external launch routes on both the standard
three-record fixture and the skewed nine-record fixture. All 17
correctness and timing stages completed.
[Stage results](gfx90a-stages.tsv) · [Image provenance](gfx90a-provenance.tsv)

The K0 and K1 screens used 31 rounds. The confirmation passes used
101 rounds and ran as separate benchmark processes in the same
container allocation on the same MI210. K0 confirmation timed all
15 workloads. Grouped K1 also checked the outputs after timing.
The duplicate image in each group gives a control for run variation.
The installed hipBLASLt version code was `100500`, revision `8faffed0f`.
[Paired timing data](gfx90a-comparison.tsv) · [Selected library kernels](gfx90a-library.tsv)

| MI210 comparison | Paired change | Middle half of paired change |
| --- | ---: | ---: |
| K0 4096³, alternating publish vs hipBLASLt `16093` | +4.32% | +4.16% to +4.55% |
| K0 4096³, prefetch-0 direct LDS vs same-width register copy | −10.61% | −10.83% to −10.38% |
| K0 K tail, wide full blocks plus scalar tail vs hipBLASLt `16093` | +45.74% | +43.76% to +46.85% |
| Grouped K1, standard packed O2/LTO off vs hipBLASLt `13430` | −0.10% | −3.42% to +5.79% |
| Grouped K1, skewed packed O2/LTO off vs hipBLASLt `13430` | +23.23% | +21.62% to +24.58% |

Alternating publish was the fastest shortlisted LLVM arm on the 4096³
K0 run. hipBLASLt's selected solution used a 32×32 tile. The
identical-image control for that group ranged from −0.31% to +0.37%.
Use the MI210 values for comparisons within this run. Clocks were
sampled after the campaign and may differ from clocks during timing.

### Grouped K1 at the same launch position

The six arms rotate one position per round. For each complete
six-round rotation, pair each arm with its reference at the same
launch position. This gives 96 pairs per comparison from the first
96 rounds. The table reports the median and middle half of
`100 × (candidate time / reference time − 1)`. Positive values
mean the candidate took longer.

| Fixture and route | O2/LTO off vs hipBLASLt `13430` | Identical-image repeat vs O2/LTO off |
| --- | ---: | ---: |
| Standard packed | +0.36% (−3.77% to +5.14%) | +6.23% (+1.10% to +11.18%) |
| Standard external | +0.87% (−3.01% to +3.95%) | +19.05% (+14.92% to +24.68%) |
| Skewed packed | +23.49% (+22.17% to +24.58%) | +5.32% (+4.62% to +6.30%) |
| Skewed external | +34.59% (+33.46% to +36.12%) | −0.36% (−0.82% to +0.27%) |

hipBLASLt retained its lead on both skewed routes. Both standard
comparisons with hipBLASLt span zero across the middle half of
the results. The persistent gap between identical images on
standard external shows that launch position alone cannot explain
the variation. The rotation also keeps the arms in the same cyclic
order, so the previous arm can still differ between matched samples.
These standard runs leave the effect of LLVM optimization level and
link-time optimization unresolved.
[Position-matched comparisons](k1-position-matched.tsv)

## MI210 follow-up ready to run

The [MI210 follow-up](../gfx90a-k0-k1-gap-20261218/README.md) gives the
exact commands to compare three K0 tail strategies and repeat the K1
timing with balanced launch order and shared HIP module handles. In
rocJitsu the separate K0 tail executed 7.2% fewer wave instructions
than the guarded tail on the aligned tail fixture. Device timing will
show whether that reduces the measured gap. K1's wide-B staging
experiment also reduced wave instructions, and its runtime effect
remains open. The follow-up includes 178,896 fractional CPU GEMM
comparisons across the 24 K0 and 16 K1 experimental images. These cover
shifted operands and both K1 launch routes.

## Verify the new MI210 variants before timing

Use the same MI210 runtime and hipBLASLt catalog as the original campaign.
The build uses the pinned ROCm 7.2.4 SDK and Ubuntu Clang 20.1.2.
Set `ROCM_PATH` or `LLVM_SDK` if either installation uses a different path.
Run all three blocks in the same Bash session from your fork checkout.

```bash
set -euo pipefail
git switch codex/tensilelite-llvm-codegen
git pull --ff-only https://github.com/davidd-amd/rocm-libraries.git codex/tensilelite-llvm-codegen
repo=$(git rev-parse --show-toplevel)
component=projects/hipblaslt/tensilelite-codegen
cd "$repo/$component"

sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
export CXX=/usr/bin/clang++-20
llvm="$sdk/lib/llvm/bin"
device=${HIP_DEVICE:-0}
out=$(mktemp -d /tmp/mi210-correctness.XXXXXX)
report="$PWD/bench/results/gfx90a-k0-k1-gap-20261218"

"$CXX" --version | grep -F '20.1.2'
"$llvm/clang++" --version | grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e'
```

### K0 tail staging

Check stock, guarded wide-tail and separate-tail images against CPU GEMM
and installed hipBLASLt. The prefetch fixtures exercise the steady loop,
the K tail and each operand’s fallback for an odd leading dimension.

```bash
python3 -B bench/gfx90a.py build --target gfx90a \
  --rocm "$sdk" --llvm-bin "$llvm" --llvm-config "$llvm/llvm-config" \
  --staging wide --prefetch 1 --lto off \
  --compare-wide-k-tail --compare-separate-k-tail \
  --jobs 4 --output "$out/gfx90a-gap-k0"

awk '$2 ~ /^gfx90a-gap-k0\// {print; n++} END {if (n != 3) exit 1}' \
  "$report/GPU-SHA256SUMS" | (cd "$out" && sha256sum --check -)

for suite in ordinary prefetch; do
  flags=()
  if [[ $suite == prefetch ]]; then flags+=(--prefetch-fixtures); fi
  python3 -B bench/gfx90a.py verify --rocm "$runtime" --device "$device" \
    --manifest "$out/gfx90a-gap-k0/manifest.json" \
    "${flags[@]}" --output "$out/k0-verify-$suite"
done
```

### Grouped K1 wide-B staging

Apply the experimental patch to a temporary source copy. Build with O2,
device LTO off and 64-bit tile rounding on. Check the standard, aligned
and skewed fixtures through both packed and external launches. Each
fixture compares output and padding against CPU GEMM and installed
hipBLASLt.

```bash
mkdir "$out/k1-src"
git -C "$repo" archive "HEAD:$component" | tar -x -C "$out/k1-src"
patch --batch -d "$out/k1-src" -p4 < "$report/k1-staging-experiment.patch"

cmake -S "$out/k1-src" -B "$out/k1-build" \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
  -DCMAKE_CXX_COMPILER="$CXX" -DTL_LLVM_CONFIG="$llvm/llvm-config" \
  -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" \
  -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
  -DTL_ENABLE_LLVM_LTO=OFF -DTL_LLVM_BACKEND_OPT_LEVEL=2 \
  -DTL_LLVM_K1_64BIT_TILE_ROUNDING=ON \
  -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_LLVM_K0_WIDE_OPERAND=b

cmake --build "$out/k1-build" --target generator-llvm-ordinary --parallel 4

k1=(python3 -B bench/gfx90a-k1.py --target gfx90a
    --rocm "$runtime" --llvm-bin "$llvm" --device "$device"
    --generator "$out/k1-build/generator-llvm-ordinary")
expected=$(awk -F '\t' '$1 == "wide-b-lto-off-round64-on" {print $2; n++}
  END {if (n != 1) exit 1}' "$report/k1-fractional-tail-checks.tsv")

"${k1[@]}" --build-only --output "$out/k1-image"
printf '%s  %s\n' "$expected" "$out/k1-image/k1.hsaco" | sha256sum --check -

for suite in standard aligned skewed; do
  flags=()
  case "$suite" in
    aligned) flags+=(--aligned-records) ;;
    skewed)  flags+=(--skewed-records) ;;
  esac
  "${k1[@]}" --rounds 0 "${flags[@]}" --output "$out/k1-verify-$suite"
  printf '%s  %s\n' "$expected" "$out/k1-verify-$suite/k1.hsaco" | sha256sum --check -
done

printf 'Correctness receipts are in %s\n' "$out"
```

These verification runs collect zero GPU timing samples. Start timing after both
K0 suites, all three K1 fixtures and every checksum pass. Preserve
the receipts in the printed directory.

## Time the verified MI210 variants

Run this section after the correctness commands above in the same Bash
session. It rechecks the K0 input hashes and prefetch fixtures. K0 timing
also checks the ordinary workloads and all selected cases against CPU GEMM
and hipBLASLt before collecting samples. A failure stops the comparison.

### K0 tail timing

Time stock, guarded wide-tail and separate-tail with the same inputs and
hipBLASLt reference. The aligned case measures the full-block path. The
three tail cases show the effect of an aligned tail and of an odd leading
dimension for either operand. The runner adds a same-image stock repeat.

```bash
timing=$(mktemp -d "$out/timing.XXXXXX")
awk '$2 ~ /^gfx90a-gap-k0\// {print; n++} END {if (n != 3) exit 1}' \
  "$report/GPU-SHA256SUMS" | (cd "$out" && sha256sum --check -)

python3 -B bench/gfx90a.py verify --rocm "$runtime" --device "$device" \
  --manifest "$out/gfx90a-gap-k0/manifest.json" --prefetch-fixtures \
  --output "$timing/k0-prefetch-check"

python3 -B bench/gfx90a.py run --rocm "$runtime" --device "$device" \
  --manifest "$out/gfx90a-gap-k0/manifest.json" \
  --baseline wide-p1-lto-off --time-hipblaslt --batch-timing \
  --case aligned --case k-tail --case k-tail-odd-a-stride --case k-tail-odd-b-stride \
  --warmups 10 --rounds 101 --output "$timing/k0-tail"
```

### Grouped K1 wide-B timing

Compare wide B with the existing scalar variants at O2 with device LTO off.
The scalar variant with 64-bit rounding isolates the staging change.
The original scalar variant shows the combined staging and rounding effect.
The matrix also includes installed hipBLASLt and a repeat of the scalar
rounding variant using the same HIP module handle.

```bash
python3 -B bench/k1-build-matrix.py --target gfx90a --backend-opt 2 --lto off \
  --compare-round64 --rocm "$sdk" --llvm-bin "$llvm" --llvm-config "$llvm/llvm-config" \
  --jobs 4 --output "$timing/gfx90a-gap-k1-images"

awk '$2 ~ /^gfx90a-gap-k1-images\// {print; n++} END {if (n != 2) exit 1}' \
  "$report/GPU-SHA256SUMS" | (cd "$timing" && sha256sum --check -)

python3 -B - "$timing/gfx90a-gap-k1-images/manifest.json" "$out/k1-image" "$expected" <<'PY'
import hashlib
import json
import os
import sys
from pathlib import Path

manifest, image_dir = map(Path, sys.argv[1:3])
spec = json.loads(manifest.read_text())
receipt = json.loads((image_dir / "verification.json").read_text())
image = image_dir / "k1.hsaco"
digest = hashlib.sha256(image.read_bytes()).hexdigest()
if digest != sys.argv[3] or digest != receipt["code_object_sha256"]:
    raise SystemExit("K1 wide-B image checksum mismatch")
spec["baseline"] = "o2-lto-off-round64"
spec["profiles"]["wide-b-lto-off-round64-on"] = {
    "file": os.path.relpath(image, manifest.parent),
    "sha256": digest,
    "backend_opt": 2,
    "lto": "off",
    "tile_rounding": "64-bit",
    "staging": "wide-b",
}
manifest.write_text(json.dumps(spec, indent=2) + "\n")
PY

k1_matrix=(python3 -B bench/gfx90a-k1.py --target gfx90a
           --rocm "$runtime" --llvm-bin "$llvm" --device "$device"
           --manifest "$timing/gfx90a-gap-k1-images/manifest.json")

k1_fixture() {
  local suite=$1
  shift
  local -a flags=()
  case "$suite" in
    aligned) flags+=(--aligned-records) ;;
    skewed) flags+=(--skewed-records) ;;
  esac
  "${k1_matrix[@]}" "${flags[@]}" "$@"
}

for suite in standard aligned skewed; do
  k1_fixture "$suite" --rounds 0 --output "$timing/k1-check-$suite"
done

for suite in standard aligned skewed; do
  for launches in 1 32; do
    k1_fixture "$suite" --balanced-order --share-module \
      --launches-per-sample "$launches" --warmups 10 --rounds 110 \
      --output "$timing/k1-$suite-$launches"
  done
done

printf 'Timing receipts are in %s\n' "$timing"
```

All three matrix correctness runs must pass on both K1 launch routes
before the timing loop starts. Each timed run checks the same inputs
before and after collecting samples. The 110 rounds cover complete
balanced cycles for the five arms. Keep raw samples private and add
relative results to the run log below.

## Image reproduction

All 59 images across gfx90a, gfx950 and gfx1250 reproduced the
published assembly, object and linked code-object hashes. The source
was `19bb571c39f62fe100eac5e97d99ffc2fac284fc`. The local image
used ROCm 10.2, the pinned AMD LLVM 22 backend
(`f58b06dce1f9c15707c5f808fd002e18c2accf7e`), and Ubuntu Clang
20.1.2 as the generator host compiler. An initial GCC 13 build
produced different hashes and did not enter the GPU campaign.
[Published shortlist proof](../k0-k1-cpu-campaign-20261218/GPU-VERIFICATION.tsv)

## CPU replay of the gfx950 and gfx1250 bundles

All 35 exact bundle images passed 112 buffer-checked long-reduction
launches in rocJitsu. K0 ran four cases per image at K=4096 or K=4097
with full or edge tiles, shifted operands and odd strides. K1 ran both
grouped launch routes per image, with five records covering K=2016 and
K=4097 and mixed epilogues. The runner checked GPU addresses above
4 GiB, compared output with CPU GEMM and checked output padding.
[Results by code-object hash](bundle-long-reduction.tsv)

Use the [pinned rocJitsu build](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu).
Set `sim` to a copy of `gfx950_mi350x.json` with `vm.target` set to
`gfx950`, or a copy of `gfx1250_mi455x.json` with `max_ticks` set to
`2000000`. Use the image and launch geometry in the bundle manifest.
Set the symbol from the image and run the matching pair.

```bash
replay="$rocjitsu_build/gfx1250_gemm_replay"
export TL_ROCJITSU_CHECK_BUFFERS=1

# gfx950
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx950-k0-long-k "$threads" "$rows" "$columns"
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx950-k1-long-k

# gfx1250
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx1250-k0-long-k "$k0_tile"
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx1250-k1-long-k "$k1_tile"
```

All 21 K0 images also passed four split-K dispatches each followed by
the original writer's conversion kernel for that target. Both workspace
planes, guard values, final D and output padding matched the CPU
reference across 84 dispatch pairs. Each image detected a deliberately
offset workspace pointer. The converter hashes are in the receipt.
[Split and conversion results](bundle-split-conversion.tsv)

```bash
# Use the original conversion image for the selected target.
# gfx950
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx950-fragment-split "$threads" "$rows" "$columns" "$converter"

# gfx1250
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx1250-fragment-split "$k0_tile" "$converter"
```

All 14 gfx950 images also passed 60,204 fractional tail-grid launches.
K0 covered K=0–257 on three output shapes with five operand layouts.
K1 covered K=0–223 on four output shapes and three layouts, across both
packed and external launch routes. Both grids checked output and padding
above 4 GiB. [gfx950 tail-grid results](bundle-gfx950-tail-grid.tsv)

```bash
# gfx950
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx950-tail-grid "$threads" "$rows" "$columns"
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx950-k1-tail-grid
```

### High-address pointer arrays and sparse grouped launches

The earlier suites checked long reductions, batch pointers and grouped
record boundaries separately. The combined cases check that those paths
work together, using the exact 35 images in the device bundles.

| Kernel | Positive launches | Deliberate errors detected | What the checks cover |
| --- | ---: | ---: | --- |
| K0 | 42 | 21 | Two distinct batches with pointer tables and matrices above 4 GiB. The cases use K=512 and K=513, staggered traversal, mixed alignment, odd strides and active beta. Redirecting batch two to batch one's A matrix must produce a mismatch only in batch two. |
| K1 | 168 | 56 | The standard, aligned, skewed and 129-record benchmark fixtures on both routes. The additional sparse fixture puts nonempty records at indices 31, 63, 127 and 128, combines K=513 tails with active beta and mixed epilogues, and checks that a partial mapped launch preserves untouched output. A shifted A pointer and missing bias must each affect only the selected record. |

Every launch checked memory accesses against the uploaded buffers. The
rocJitsu race detector reported zero races across all 287 launches,
including the deliberately perturbed cases.
[Combined checks by code-object hash](bundle-combined-fixtures.tsv)

The four gfx950 K1 images matched CPU GEMM on the same nine-record
workload used by the MI350X skewed benchmark. Repeat on hardware to
check that launch against CPU GEMM on the board itself.

Use the same simulator profiles and replay executable as above. To
reproduce the race checks, add `"wait_checking": "on"`,
`"require_all_plugins": true`, `"plugins": {"race": {}}` and
`"sinks": {"types": ["stderr"]}` at the top level of the simulator
configuration. Put the directory containing `librocjitsu_plugin_race.so`
on `LD_LIBRARY_PATH`. The runner reports one race summary per launch.

```bash
# gfx950
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx950-k0-long-pointer-array "$threads" "$rows" "$columns"
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx950-k1-bundle-fixtures

# gfx1250
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx1250-k0-long-pointer-array "$k0_tile"
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx1250-k1-bundle-fixtures "$k1_tile"
```

## Run gfx950 or gfx1250 with prebuilt images

Run all three blocks in the same Bash session on the matching GPU host.
Set `target` and `bundle` for the archive you copied. Use the installed
ROCm runtime and development tools, with a hipBLASLt catalog that supports
the target. Use a fresh run directory for each board.

```bash
set -euo pipefail
target=gfx950  # Set gfx1250 for the gfx1250 bundle.
bundle="/path/to/$target-k0-k1-device-inputs.zip"
export ROCM_PATH="${ROCM_PATH:-/opt/rocm}"
export CXX="${CXX:-/usr/bin/clang++-20}"
device=${HIP_DEVICE:-0}

git switch codex/tensilelite-llvm-codegen
git pull --ff-only https://github.com/davidd-amd/rocm-libraries.git codex/tensilelite-llvm-codegen
cd "$(git rev-parse --show-toplevel)/projects/hipblaslt/tensilelite-codegen"

case "$target" in
  gfx950) count=14 ;;
  gfx1250) count=21 ;;
  *) printf 'Unsupported target %s\n' "$target" >&2; exit 1 ;;
esac
scratch=$(mktemp -d "/tmp/tensilelite-$target.XXXXXX")
python3 -B -m zipfile -e "$bundle" "$scratch"
out="$scratch/$target"
checksums="$PWD/bench/results/k0-k1-cpu-campaign-20261218/GPU-SHA256SUMS"

check_images() (
  set -o pipefail
  awk -v target="$target" -v count="$count" 'index($2, target "-") == 1 {print; found++}
    END {if (found != count) exit 1}' "$checksums" |
    (cd "$out" && sha256sum --check -)
)
check_images
```

### Verify against CPU GEMM and hipBLASLt

Run both K0 suites and the selected K1 fixtures before any timing.
K1 checks both packed and external launches. A correctness failure
or a missing hipBLASLt solution stops the sequence. Record the failing
fixture and installed library version before retrying.

```bash
k0_manifest="$out/$target-k0/manifest.json"
k1_manifest="$out/$target-k1/manifest.json"
python3 -B bench/gfx90a.py verify --device "$device" --manifest "$k0_manifest" \
  --prefetch-fixtures --output "$out/$target-k0-prefetch-verify"
python3 -B bench/gfx90a.py verify --device "$device" --manifest "$k0_manifest" \
  --output "$out/$target-k0-verify"

k1_fixtures=(standard skewed)
if [[ $target == gfx1250 ]]; then k1_fixtures+=(aligned late); fi
k1_fixture() {
  local fixture=$1
  shift
  local -a flags=()
  if [[ $fixture != standard ]]; then flags+=("--$fixture-records"); fi
  python3 -B bench/gfx90a-k1.py --target "$target" --device "$device" \
    --manifest "$k1_manifest" "${flags[@]}" "$@"
}
for fixture in "${k1_fixtures[@]}"; do
  k1_fixture "$fixture" --rounds 0 --output "$out/$target-k1-$fixture-verify"
done
```

### Time the verified images

The screen uses 31 rounds and confirmation uses 101. The runners
repeat correctness against hipBLASLt before timing each comparison.
The standard stages include a same-image repeat. The separate grouped
runs time the skewed fixture on both targets, plus aligned and
129-record fixtures on gfx1250.

```bash
check_images
for stage in screen confirm; do
  python3 -B bench/gpu-run.py k0 "$stage" --device "$device" \
    --manifest "$k0_manifest" --output "$out/$target-k0-$stage"
  python3 -B bench/gpu-run.py k1 "$stage" --device "$device" \
    --manifest "$k1_manifest" --output "$out/$target-k1-$stage"
done
for fixture in "${k1_fixtures[@]:1}"; do
  k1_fixture "$fixture" --warmups 10 --rounds 101 --output "$out/$target-k1-$fixture"
done
printf 'Device receipts are in %s\n' "$out"
```

The bundles omit CPU generation samples. Use CPU build manifests for
reports that compare generation cost with GPU runtime.
[Build from source](../k0-k1-cpu-campaign-20261218/GPU.md#cpu-build-setup)

## gfx950 results on Alola

MI350X job `68909281` passed the K0 prefetch fixtures and all 15 K0
workloads against CPU GEMM and installed hipBLASLt, then completed
K0 screen and confirmation timing. Standard grouped K1 passed
verification and both timing stages on the packed and external routes.
The installed catalog had no solution for skewed K1. The separate
4096³ comparison with explicit hipBLASLt algorithm `63943` passed.

For the catalog-limited skewed K1 fixture, use the gfx950 bundle setup
above and run the four K1 profiles against CPU GEMM on the MI350X.
This records device correctness on both launch routes and collects
zero timing samples.

```bash
[[ $target == gfx950 ]] && check_images &&
python3 -B bench/gfx90a-k1.py --target gfx950 --device "$device" \
  --manifest "$out/gfx950-k1/manifest.json" --skewed-records --cpu-only \
  --rounds 0 --output "$out/gfx950-k1-skewed-cpu-reference-verify"
```

The fastest LLVM arm in both 4096³ comparisons used a 64×64 tile,
prefetch 1, transposing B reads, and interleaved direct-to-LDS staging
with LTO off. The library version code was `100400`, revision `9811f2ea`.
Positive paired changes mean the LLVM kernel took more GPU time.

| hipBLASLt reference | LLVM paired median change | Middle half of paired changes |
| --- | ---: | ---: |
| Heuristic `62155`, 32×32 tile | −66.02% | −66.30% to −65.77% |
| Explicit `63943`, 256×256 tile | +184.37% | +181.22% to +187.03% |

MI355X retry `68919154` passed the K0 prefetch fixtures, all 15 K0
workloads, and standard grouped K1 verification and timing on both
routes. The missing skewed K1 solution set the job's exit status.
The separate explicit-library 4096³ comparison completed.
The fastest LLVM arm used the same 64×64 interleaved image as on MI350X.

| MI355X hipBLASLt reference | LLVM paired median change | Middle half of paired changes |
| --- | ---: | ---: |
| Heuristic `62155`, 32×32 tile | −65.20% | −65.42% to −65.09% |
| Explicit `63943`, 256×256 tile | +170.08% | +168.71% to +173.54% |

MI350X job `68919155` verified all nine skewed K1 records on both
packed and external routes against CPU GEMM, including the checks
after timing. The installed catalog lacks a grouped solution for this
fixture. Pairing by launch position across complete five-round rotations
gave 100 comparisons per route. Relative to O2 with LTO off, the O1
profiles took 3.10–3.49% longer on packed records and 2.32% longer on
external records by paired median. The identical-image median change
was zero on both routes. The middle half of O2 LTO-on changes reached
zero on both routes.
[Relative timing comparisons](gfx950-k1-skewed-position-matched.tsv)

MI355X job `68921686` repeated the CPU-reference skewed K1 check and
timing. All nine records passed on both routes, including the checks
after timing. Using the same position-matching method, both O1 variants
took 3.32% longer on packed records and 2.06% longer on external records
by paired median versus O2/LTO off. Both identical-image medians were
zero. The middle half of the O2 LTO-on changes overlapped the
identical-image control on both routes.
[MI355X relative comparisons](gfx950-mi355x-k1-skewed-position-matched.tsv)

### Assembly comparison on gfx950

The exact image from the winning LLVM arm uses direct-to-LDS global
loads and transposing LDS reads. The explicit 256×256 library solution
uses a K step of 64, buffer loads into VGPRs, and separate wide LDS
stores. Its steady loop interleaves LDS reads and operand permutations
with MFMA instructions. The different tile sizes and schedules make
the timing gap a joint effect.

The LLVM 64×64 loop moved one MFMA accumulator fragment from AGPRs to
VGPRs and back on the loop path. The library kept its accumulator
fragments in AGPRs through the steady loop. The patch carries each MFMA
fragment as a separate loop PHI on the interleaved path when each LDS
block contains one MFMA step. Apply it with `patch -p1` in the codegen
directory at `38e5dc25137` and build with the pinned container from
[the GPU runbook](../k0-k1-cpu-campaign-20261218/GPU.md).

The linked 64×64 variant with prefetch 1 kept all four MFMA operations
and both direct-to-LDS loads in the steady loop. The four accumulator
reads and four writes disappeared from that loop. Both images passed
the five prefetch fixtures and all 15 workloads on MI350X in job
`68919166`. Job `68919625` completed the 4096³ comparison over
101 rounds at four launches per sample. The source commit recorded in
the timing receipt identifies the archived runner. Both images passed
the timing run's correctness check with hipBLASLt algorithm `63943`.

| Paired comparison | Median GPU time change | Middle half of paired changes |
| --- | ---: | ---: |
| Split accumulator vs original LLVM | −1.20% | −1.91% to −0.36% |
| Identical-image repeat vs original LLVM | +0.23% | −0.78% to +0.90% |
| Split accumulator vs hipBLASLt `63943` | +176.48% | +173.24% to +179.31% |


MI350X repeat job `68921715` used the same frozen images and explicit
hipBLASLt algorithm `63943` for the 4096³ workload. Both sample sizes
passed all 15 correctness workloads. The runner at `4344feaef23` used
101 rounds and 10 warmups at each sample size in one allocation.

| Launches per sample | Split accumulator median (middle half) | Identical-image control median (middle half) |
| ---: | ---: | ---: |
| 4 | −1.28% (−1.92% to −0.36%) | +0.07% (−0.61% to +0.83%) |
| 32 | −2.18% (−3.74% to −1.05%) | −0.13% (−2.55% to +2.51%) |

Both columns show paired GPU time changes relative to original LLVM.
The middle halves overlap at both sample sizes, so the PHI change
remains a prototype.

[Prototype patch](gfx950-split-accumulator-phi.patch) · [LLVM accumulation loop](../../../llvm-lds-reduction.cpp)

## gfx950 4096³ control

After the gfx950 checks pass, continue in the same Bash session. Repeat
the 4096³ workload with the explicit 256×256 hipBLASLt solution. Use a fresh output
directory on each board. Algorithm selection depends on the installed
catalog, so keep its version and revision with the result.

```bash
[[ $target == gfx950 ]] && check_images &&
python3 -B bench/gfx90a.py run --batch-timing --time-hipblaslt \
  --device "$device" --manifest "$out/gfx950-k0/manifest.json" \
  --case large --hipblaslt-algorithm 63943 --warmups 10 --rounds 101 \
  --output "$out/gfx950-k0-large-63943"
```

## Verify and time gfx950 Stream-K row 162

Run on a full gfx950 device with eight XCDs, using the ROCm 7.2.4 LLVM SDK
and a compatible HIP and hipBLASLt development installation.
This comparison launches the pinned original hipBLASLt row 162 code object
directly. It uses the same 216-byte packet, matrices, and workgroup grid
for each original/LLVM pair. Row 162 is a catalog-local identifier. The
installed hipBLASLt heuristic can select a different kernel or split count.
[CPU replay and original artifact hashes](../llvm-coverage-20261219/gfx950-stream-k-four-parts.md)

### Build the six LLVM images and the HIP runner

Run the blocks in the same Bash session from your fork checkout.

```bash
set -euo pipefail
git switch codex/tensilelite-llvm-codegen
git pull --ff-only https://github.com/davidd-amd/rocm-libraries.git codex/tensilelite-llvm-codegen
repo=$(git rev-parse --show-toplevel)
cd "$repo/projects/hipblaslt/tensilelite-codegen"

sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx950-stream-k-row162.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}

"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm_config" --version | tee "$out/llvm-config.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
git rev-parse HEAD > "$out/revision.txt"

for lto in OFF ON; do
  build="$out/build-$lto"
  mkdir -p "$out/$lto"
  cmake -S . -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for parts in 2 3 4; do
    base="$out/$lto/split$parts"
    "$build/generator-llvm-ordinary" --emit-config "k0-160x32-sk5-split${parts}-depth128" \
      --target gfx950 --output "$base.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
done

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" bench/k0-bench.cpp "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"
```

### Prepare the pinned original

Use `uv` to build the pinned writer's Python environment in a separate
worktree. To use a prebuilt copy from another machine, set
`ROW162_ORIGINAL` to its path before running this block. The helper
verifies the code object's hash and prints the ELF symbol in either case.

```bash
original="$out/original-162.hsaco"
writer="$out/row162-writer"
if [[ -n ${ROW162_ORIGINAL:-} ]]; then cp "$ROW162_ORIGINAL" "$original"; fi
if [[ -f "$original" ]]; then
  python3 -B bench/prepare-gfx950-stream-k-row162.py --rocm-root "$sdk" \
    --output "$original" > "$out/original-162.log"
else
  git -C "$repo" worktree add --detach "$writer" 507324fffa540b53e9e2d4da45ddce57742c5417
  (cd "$writer/projects/hipblaslt/tensilelite" && ROCM_PATH="$sdk" uv sync)
  python3 -B bench/prepare-gfx950-stream-k-row162.py --writer-root "$writer" \
    --writer-python "$writer/projects/hipblaslt/tensilelite/.venv/bin/python" \
    --rocm-root "$sdk" --output "$original" > "$out/original-162.log"
fi
original_symbol=$(tail -n 1 "$out/original-162.log")
test -n "$original_symbol"
```

### Check correctness, then time

The runner checks each original and LLVM image against the same CPU
reference on a batched edge and cancellation case (321×35×513, batch 2)
and a dense case (2560×1024×4096). Each part count must pass the workspace,
final D, guard, and flag checks. The timing command repeats both checks
before measuring the dense case.

```bash
for lto in OFF ON; do
  "$out/k0-bench" --stream-k-row162 verify "$original" "$original_symbol" \
    "$out/$lto/split2.hsaco" "$out/$lto/split3.hsaco" "$out/$lto/split4.hsaco" \
    | tee "$out/verify-$lto.tsv"
done

for lto in OFF ON; do
  "$out/k0-bench" --stream-k-row162 time "$original" "$original_symbol" \
    "$out/$lto/split2.hsaco" "$out/$lto/split3.hsaco" "$out/$lto/split4.hsaco" 12 102 \
    | tee "$out/timing-$lto.partial.tsv"
  mv "$out/timing-$lto.partial.tsv" "$out/timing-$lto.tsv"
done
sha256sum "$original" "$out"/{OFF,ON}/split{2,3,4}.hsaco | tee "$out/images.sha256"
printf 'Results and provenance in %s\n' "$out"
```

Compare the LLVM and original times for the same part count in each LTO
run. Each `row162_sample` line gives the round, pair position, part count,
implementation, and GPU time in microseconds. The runner rotates launch
order and excludes buffer initialization and readback from those samples.
The command renames the timing TSV after the post-timing correctness check.
Keep raw samples and timing receipts in the private run archive with the
verification TSVs, image hashes and source revision.

### MI350X results

Alola job `68922673` ran on a full MI350X with HIP runtime and driver
`71460850`. The images came from `5f32b9f2c6e` using AMD LLVM 22
`f58b06dce` and host Clang 20.1.2. The device container built the runner
at `324762a3f15` with GCC 13.3.1. The original and both LLVM four-part
images matched the published CPU replay hashes.

For both LTO settings, the original and all three LLVM images passed
the batched edge and dense cases against CPU GEMM. Checks covered final D,
valid workspace partials, guards, padding, and restored counters. The dense
case passed again after timing. Each row below has 102 matched pairs after
12 warmup rounds, with alternating implementation order.

| Device LTO | Parts | Median GPU time change vs. pinned row 162 | Middle half of paired changes |
| --- | ---: | ---: | ---: |
| Off | 2 | +485.97% | +479.59% to +493.03% |
| Off | 3 | +485.64% | +478.35% to +492.25% |
| Off | 4 | +461.28% | +454.95% to +471.96% |
| On | 2 | +500.71% | +496.02% to +508.67% |
| On | 3 | +491.73% | +481.60% to +500.48% |
| On | 4 | +460.42% | +455.18% to +467.09% |

In both four-part LLVM images the descriptor sets
`.amdhsa_next_free_vgpr` to 256 and reserves 13,188 bytes of LDS. The
original sets it to 204 and reserves 54,784 bytes of LDS. Its assembly
issues 128-bit buffer loads and uses two-step global prefetch. LLVM
uses 32-element LDS staging within each logical K block of 128.
The archived assemblies support a controlled follow-up on the staging
and prefetch schedule. The timing comparison holds the launch packet
and part count fixed and measures the complete kernel.

### Compare four-part 128-bit loads and two-bank prefetch

Both experiments passed CPU replay with LTO off and on. In an aligned
replay, 128-bit loads reduced VMEM reads from 8,320 to 1,600. Earlier
publication into a second LDS bank reduced barriers from 872 to 584
with scalar loads. The instruction counts describe each change.
[Correctness and CPU trace evidence](../llvm-coverage-20261219/gfx950-stream-k-four-part-perf.md)

Run the six-image build and original preparation above. Continue in the
same shell with the current HIP runner and `$out/$lto/split4.hsaco` for
each LTO mode. The same four-part packet goes to the pinned original,
scalar LLVM baseline, 128-bit load variant, and scalar prefetch variant.

```bash
for lto in OFF ON; do
  for variant in wide128 prefetch2; do
    base="$out/$lto/split4-$variant"
    "$out/build-$lto/generator-llvm-ordinary" --emit-config \
      "k0-160x32-sk5-split4-depth128-$variant" --target gfx950 --output "$base.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  "$out/k0-bench" --stream-k-row162-four verify "$original" "$original_symbol" \
    "$out/$lto/split4.hsaco" "$out/$lto/split4-wide128.hsaco" "$out/$lto/split4-prefetch2.hsaco" \
    | tee "$out/verify-four-$lto.tsv"
done

for lto in OFF ON; do
  "$out/k0-bench" --stream-k-row162-four time "$original" "$original_symbol" \
    "$out/$lto/split4.hsaco" "$out/$lto/split4-wide128.hsaco" "$out/$lto/split4-prefetch2.hsaco" 12 104 \
    | tee "$out/timing-four-$lto.partial.tsv"
  mv "$out/timing-four-$lto.partial.tsv" "$out/timing-four-$lto.tsv"
done
sha256sum "$original" "$out"/{OFF,ON}/split4{,-wide128,-prefetch2}.hsaco > "$out/images-four.sha256"
```

Timing repeats the batched edge and dense correctness checks for every arm
before the first sample. The runner checks the dense case again after the
last sample. Compare each variant to the scalar LLVM baseline and pinned
original in the same LTO run. The `row162_four_sample` records give the
round, launch position, part count, arm, and GPU microseconds.

### Four-part results on MI350X

Alola job `68927103` used generator and runner sources at `e6c4f072eb6`.
The Alola container built both with GCC 13.3.1 and built the LLVM images
with its AMD LLVM 23 SDK at `52226beb248f` plus patch `440716f8b87b`.
The build used the container's exact versioned zlib and zstd libraries
to resolve the SDK's linker flags. Both focused Stream-K CTests passed.
The original image matched the pinned hash, and the six LLVM image
hashes differ from the LLVM 22 CPU replay images.

Both LTO runs passed the batched edge and dense workspace, output,
guard, and counter checks for all four arms. The dense checks passed
again after timing. The table pairs GPU times within each of 104
measured rounds after 12 warmup rounds.

| Device LTO | LLVM arm | Median vs. scalar LLVM (middle half) | Median vs. pinned original |
| --- | --- | ---: | ---: |
| Off | Scalar baseline | — | +463.03% |
| Off | 128-bit staging | −21.85% (−23.01% to −20.45%) | +341.25% |
| Off | Scalar two-bank prefetch | +1.70% (+0.12% to +3.85%) | +472.31% |
| On | Scalar baseline | — | +461.60% |
| On | 128-bit staging | −21.63% (−23.09% to −20.92%) | +338.28% |
| On | Scalar two-bank prefetch | −2.02% (−2.96% to −0.35%) | +450.04% |

The 128-bit staging arm took about 22% less GPU time than scalar LLVM
in both builds, and about 4.4× the pinned original's GPU time. The
scalar two-bank result changed direction with LTO. The private receipt
contains the linked images, assemblies, build logs, and timing samples.

### Compare combined 128-bit loads and two-bank prefetch

The combined four-part profile passed workspace and D checks against
the pinned original in both device LTO builds on the CPU. On the aligned
replay, it kept the 128-bit variant's memory read count and reduced
barriers from 872 to 584. [Combined profile CPU evidence](../llvm-coverage-20261219/gfx950-stream-k-four-part-perf.md#combine-128-bit-loads-with-two-bank-prefetch)

Use the same Bash session after building the images and preparing the
pinned original above. Build the wide-only and combined arms with the
same SDK and LTO settings. The runner launches all three arms with
the same four-part packet and checks the batched edge and dense cases
before timing. It checks dense output and workspace again after timing.

```bash
for lto in OFF ON; do
  for variant in wide128 wide128-prefetch2; do
    base="$out/$lto/split4-$variant"
    "$out/build-$lto/generator-llvm-ordinary" --emit-config \
      "k0-160x32-sk5-split4-depth128-$variant" --target gfx950 --output "$base.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
  "$out/k0-bench" --stream-k-row162-combined verify "$original" "$original_symbol" \
    "$out/$lto/split4-wide128.hsaco" "$out/$lto/split4-wide128-prefetch2.hsaco" \
    | tee "$out/verify-combined-$lto.tsv"
done

for lto in OFF ON; do
  "$out/k0-bench" --stream-k-row162-combined time "$original" "$original_symbol" \
    "$out/$lto/split4-wide128.hsaco" "$out/$lto/split4-wide128-prefetch2.hsaco" 12 102 \
    | tee "$out/timing-combined-$lto.partial.tsv"
  mv "$out/timing-combined-$lto.partial.tsv" "$out/timing-combined-$lto.tsv"
done
sha256sum "$original" "$out"/{OFF,ON}/split4-{wide128,wide128-prefetch2}.hsaco \
  > "$out/images-combined.sha256"
```

Each complete six-round cycle balances launch positions and predecessors.
The `row162_combined_sample` records give the round, launch position, part
count, arm, and GPU microseconds. Compare `combined` with `load128` and
`original` within each round and LTO build.

#### Combined profile results on MI350X

Alola job `68927434` built the generator and HIP runner at
`46e44dccf07` in the same GCC 13.3.1 and AMD LLVM 23 container used for
job `68927103`. The wide-only images were byte-identical to the previous
run, and the original matched the pinned hash. Both focused Stream-K
CTests passed.

All three arms passed the batched edge and dense checks for workspace,
D, guards, padding, and restored counters in both LTO builds. The dense
case passed again after timing. Each comparison uses 102 matched rounds
after 12 warmup rounds with the six-round launch order above.

| Device LTO | Comparison | Paired median GPU time change | Middle half of paired changes |
| --- | --- | ---: | ---: |
| Off | Wide only vs. pinned original | +333.73% | +327.70% to +345.92% |
| Off | Combined vs. wide only | −1.25% | −2.68% to −0.13% |
| Off | Combined vs. pinned original | +328.47% | +322.17% to +337.35% |
| On | Wide only vs. pinned original | +336.50% | +330.92% to +344.69% |
| On | Combined vs. wide only | −0.44% | −2.31% to +0.98% |
| On | Combined vs. pinned original | +332.73% | +325.43% to +340.14% |

The combined profile reserves 29,572 bytes of LDS per workgroup,
up from 13,188 for wide only. With LTO off, the descriptor's
`.amdhsa_next_free_vgpr` rose from 253 to 318. With LTO on, it went
from 249 to 247. The paired changes show a small gain with LTO off
and a middle half spanning zero with LTO on. Keep the combined
profile experimental. Assemblies and raw receipts are in the private
run archive.

## Prepared comparisons awaiting GPU results

| Board | Comparison | Run instructions |
| --- | --- | --- |
| MI210 | Pinned writer, two-bank LLVM and one-bank LLVM for the 128×16 and 16×128 grouped kernels | [Check both launch routes and time the three arms](../llvm-coverage-20261219/gfx90a-k1-single-bank-lds-device.md) |
| gfx1250 | Pinned writer versus direct, cooperative and Tensor DMA staging for grouped K1 | [Run the small-launch checks and the 192-workgroup throughput comparison](../llvm-coverage-20261219/gfx1250-gridbased-grouped-device.md) |
| MI350X | Pinned writer versus gfx950 row 162 LDS-offset, bounded-address and rotated variants | [Check workspace and final D, then time the matched four-part arms](../llvm-coverage-20261219/gfx950-stream-k-row162-lds-a-offsets.md) |

## Share a completed run

Add each completed comparison to the run log. Publish the image hashes,
the correctness receipt and relative timing comparisons. Keep the raw
samples, timed receipts and manifests that contain timings in the
private run directory. Record the selected hipBLASLt algorithm and
revision, and whether correctness used CPU GEMM alone or also
hipBLASLt.

| Board and comparison | Generator commit | ROCm | Device checks | Timing evidence |
| --- | --- | --- | --- | --- |
| MI210 original shortlist | `19bb571c39f` | 10.2 | 24 images passed against CPU GEMM and hipBLASLt | [Paired timings](gfx90a-comparison.tsv) · [K1 position-matched timings](k1-position-matched.tsv) |
| MI350X Stream-K row 162 | `5f32b9f2c6e` | 7.2.4 LLVM SDK | Original and six LLVM images passed against CPU GEMM | [Paired relative timings](#mi350x-results) |
| MI350X Stream-K row 162 four-part staging | `e6c4f072eb6` | AMD LLVM 23 SDK | Original and six LLVM images passed workspace and output checks | [Paired relative timings](#four-part-results-on-mi350x) |
| MI350X Stream-K row 162 combined staging | `46e44dccf07` | AMD LLVM 23 SDK | Original and four LLVM images passed workspace and output checks | [Paired relative timings](#combined-profile-results-on-mi350x) |

Save one receipt per board and comparison. When a run fails or the
installed library catalog has no solution for a fixture, record the
fixture, library version and error before retrying. Keep the manifest
and correctness receipt with any later timing results.

Check a standard shortlist receipt without starting a device run. Use
the board's own output directory and set `target` and `out` as in the
bundle commands above.

```bash
(
  set -e
  for kernel in k0 k1; do
    for stage in screen confirm; do
      group="$target-$kernel"
      python3 -B bench/gpu-run.py "$kernel" "$stage" \
        --manifest "$out/$group/manifest.json" \
        --output "$out/$group-$stage" --check-only
    done
  done
)
```
