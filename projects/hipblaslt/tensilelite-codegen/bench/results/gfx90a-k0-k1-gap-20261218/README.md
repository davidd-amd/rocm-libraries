# MI210 K0 tail and K1 grouped routing

**The K0 tail was already aligned in the MI210 benchmark.** Keeping wide loads
for its full blocks reduced the number of vector loads by 75% in the CPU
replay. The best K0 tail image was still 45.7% slower than hipBLASLt on
the MI210. For K1, moving large records first reduced the work of the
grouped lookup, with about 4.4% fewer wave instructions in the packed
replay. The physical timing of that change is pending.
[MI210 timings](../k0-k1-gpu-shortlists-20261218/README.md)

## K0 tail control

The device benchmark's 1024×1024×1025 case uses leading dimensions
`lda=1028` and `ldb=1024` in FP16 elements. Both meet the eight-byte
alignment for wide loads. The CPU replay reduces M and N to 64 to
exercise the same K loop with four workgroups. Each replay checks
CPU GEMM, padding and the uploaded buffer bounds.

| Build and CPU fixture | Wave instructions | Vector loads | Half loads | Wide loads |
| --- | ---: | ---: | ---: | ---: |
| Stock wide staging, K=1024 | 58,416 | 1,024 | 0 | 1,024 |
| Stock wide staging, K=1025 | 117,856 | 4,164 | 4,164 | 0 |
| Wide-tail staging, K=1024 | 68,976 | 1,024 | 0 | 1,024 |
| Wide-tail staging, K=1025 | 71,264 | 1,056 | 32 | 1,024 |
| Wide-tail staging, K=1025, either odd leading dimension | 117,792 | 4,164 | 4,164 | 0 |
| Separate tail, K=1025 | 66,168 | 1,092 | 68 | 1,024 |

Stock staging requires the entire reduction extent to contain complete
blocks before taking the wide path. The wide-tail variant keeps the 32
complete blocks wide and loads the final element with the scalar path.
It executes more instructions than stock at K=1024, even though the
number and width of its vector loads are identical.
[Staging eligibility and tail generation](../../../llvm-lds-reduction.cpp)

The separate-tail variant drains the full-block prefetch loop before
staging the partial block. It executes 7.2% fewer wave instructions than
wide-tail staging for this aligned tail, with 36 more scalar half-load
instructions. It executes 63,296 wave instructions at K=1024 and 122,576
with either odd leading dimension. All three images passed 896
CPU-GEMM and buffer-bound checks each across all tail lengths, edges,
active beta, alpha zero and shifted bases.
Each image also passed pointer-array and split-workspace checks with
aligned inputs. The negative controls detected a wrong second-batch A
address and a shifted workspace. The separate-tail image passed all four
instruction-profile cases with the rocJitsu race detector enabled.

The 24-image K0 sweep crossed the three tail choices, padded or compact
LDS, O1 or O2 and device LTO on or off. The separate tail executed
7.1% to 12.2% fewer wave instructions than the guarded tail on the
aligned K-tail fixture. With an odd leading dimension, the change
ranged from 0.4% fewer to 4.1% more. All 21,624 CPU GEMM and address-route
launches passed, and all 48 deliberately incorrect matrix or workspace
addresses were detected. [All 96 instruction replays](k0-factorial-counts.tsv)

All 24 images also passed 3,870 seeded fractional cases per image.
These covered every K from 0 to 257, three output shapes, active beta,
and shifted or odd-stride operands. The runner checked CPU GEMM and
output padding with addresses above 4 GiB.
[92,880 fractional checks by image](k0-fractional-tail-checks.tsv)

## K1 record-order control

All three orders below run the same nine problems, 116 workgroups and
697 MFMA instructions. The kernel visits records in order and subtracts
their workgroup counts until it finds the current workgroup's record.
Sorting by workgroup count changes how far the workgroups search without
changing the matrix sizes, strides, batches, or epilogues.

| O2, device LTO off | Record visits | Packed scalar loads | External scalar loads | Packed wave instructions |
| --- | ---: | ---: | ---: | ---: |
| Original order | 559 | 1,930 | 2,278 | 238,528 |
| Largest first | 252 | 1,316 | 1,664 | 228,090 |
| Smallest first | 908 | 2,628 | 2,976 | 250,394 |

Record visits are a host calculation from the fixture's 16×16 grid counts.
Scalar loads and wave instructions are measured in rocJitsu, including the
dispatch setup. The counts establish a routing cost. MI210 timing with
matched launch positions and both sample sizes below will show how much
that cost contributes to the total.
[Grouped lookup](../../../llvm-k0-routing.cpp#L94) · [All 48 CPU dispatches](instruction-counts.tsv)

The existing opt-in 64-bit tile rounding reduced the skewed packed
count from 238,528 to 235,174 wave instructions and the external count
from 239,920 to 236,566. Both routes executed the same scalar loads and
MFMA instructions as before. [Candidate instruction counts](candidate-instruction-counts.tsv)

An experimental reverse lookup used the packed record-start table.
It checked candidate record sizes so a zero start could represent either
the first nonempty record or an empty record. The original skewed order
used 285 fewer scalar loads than stock. Largest-first used 636 more.
The external route used the same number of scalar loads and more wave
instructions. The prototype passed 1,312 grouped dispatches covering
empty records, boundaries and workgroup mapping through 129 records.
The GPU run below uses the forward lookup.
[Prototype patch](packed-start-experiment.patch) · [Instruction counts](packed-start-counts.tsv)

### K1 operand staging pilot

Sixteen scratch images crossed scalar, wide A, wide B and both-wide
staging with tile rounding and device LTO on and off at O2. The
wide-B build with rounding on and LTO off reduced the original
skewed fixture's vector loads from 5,360 to 4,988 on both routes.
Wave instructions fell 3.4% on each route compared with scalar
staging and rounding off. With rounding and LTO held fixed, wide B
reduced packed skewed wave instructions by 2.0% to 2.1%. Both-wide
staging had the lowest instruction count on the standard three-record
fixture.

Each image passed 1,312 grouped route and mapping checks. It also
passed 5,376 fractional tail checks across both launch routes, covering
K from 0 to 223, three operand layouts, mixed epilogues and allocations
above 4 GiB. All 16 images matched CPU GEMM and preserved padding.
[86,016 fractional checks by image](k1-fractional-tail-checks.tsv)

The patch reuses K0's staging routines and selects a separate scalar
tail for the wide K1 builds. Configure a detached copy with the patch applied,
then build `generator-llvm-ordinary` using the same LLVM SDK as the GPU
runbook. Use `TL_ENABLE_LLVM_K0_WIDE_STAGING=ON` and
`TL_LLVM_K0_WIDE_OPERAND=b` for wide B, and select rounding and device
LTO with the flags recorded in the TSV profile names. The device timing
commands below use the original scalar K1 stages.
[Staging experiment patch](k1-staging-experiment.patch) · [128 instruction replays](k1-staging-counts.tsv)

The linked images show a resource trade-off. At O2 with device LTO off,
the separate K0 tail uses 72 VGPRs versus 64 for the guarded tail, with
12,672 LDS bytes for both. Wide B with 64-bit rounding uses 87 SGPRs
versus 75 for scalar K1, with 104 VGPRs and 6,528 LDS bytes for both.
[Resources from the linked code objects](variant-resources.tsv)

## Race checks for the MI210 follow-up

rocJitsu reported zero races in 24 correctness replays. The K0 sweep ran
stock, guarded wide-tail and separate-tail on full blocks, an aligned tail
and odd A or B leading dimensions. The K1 sweep ran scalar and wide-B
with the same 64-bit rounding and LTO settings. It covered packed and
external launches on the standard, skewed and largest-first fixtures.
[Race checks by image and fixture](rocjitsu-race-checks.tsv)

## Reproduce the CPU counts

Use the [pinned rocJitsu runner build](../../README.md#verify-gfx1250-k0-and-k1-in-rocjitsu)
and the [published gfx90a manifests](../k0-k1-cpu-campaign-20261218/GPU.md#gfx90a-images).
Run from the component directory.

```bash
TL_ROCJITSU_CHECK_BUFFERS=1 python3 -B bench/gfx90a-gap-profile.py \
  --runner "$rocjitsu_build/gfx1250_gemm_replay" \
  --config "$rocjitsu_src/configs/gfx90a_mi210_kmd.json" \
  --llvm-bin "$LLVM_BIN" \
  --k0-manifest "$out/gfx90a-k0/manifest.json" \
  --k1-manifest "$out/gfx90a-k1/manifest.json" \
  --output "$out/gfx90a-gap-cpu"
```

### Replay a prepared image against CPU GEMM

For the fractional K0 tail grid and the K1 grouped tail grid, point
rocJitsu's functional profile at gfx90a and enable its buffer checks.
Select an image and the corresponding symbol from its build receipt.
The runner compares output values and preserved padding, and returns a
nonzero exit status if a comparison fails. The K0 route check also
requires both deliberately incorrect addresses to fail.

```bash
replay="$rocjitsu_build/gfx1250_gemm_replay"
sim="$out/gfx90a-functional.json"
python3 -B - "$rocjitsu_src/configs/gfx90a_mi210_kmd.json" "$sim" <<'PYCONFIG'
import json
import sys
from pathlib import Path

source, output = map(Path, sys.argv[1:])
config = json.loads(source.read_text())
config["vm"]["target"] = "gfx90a"
config["exec_mode"] = "functional"
output.write_text(json.dumps(config))
PYCONFIG
export TL_ROCJITSU_CHECK_BUFFERS=1
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx90a-k0-fractional-tail-grid
"$replay" "$sim" "$k0_image" "$k0_symbol" --gfx90a-k0-tail-routes
"$replay" "$sim" "$k1_image" "$k1_symbol" --gfx90a-k1-tail-grid
```

## Follow-up device timings

Set up `out`, `LLVM_BIN`, `LLVM_CONFIG`, `CXX` and the gfx90a
images with the [GPU runbook](../k0-k1-cpu-campaign-20261218/GPU.md).
Check the published image hashes before selecting the controls. Use the
MI210 runtime and catalog for verification and timing.

```bash
target=gfx90a
gap_checksums="$PWD/bench/results/gfx90a-k0-k1-gap-20261218/GPU-SHA256SUMS"
check_gap_images() (
  set -o pipefail
  awk -v group="$1/" 'index($2, group) == 1 {print; found=1}
    END {if (!found) exit 1}' "$gap_checksums" |
    (cd "$out" && sha256sum --check --quiet -)
)
check_images &&
python3 -B bench/gfx90a.py build --target gfx90a --staging wide --prefetch 1 --lto off \
  --compare-wide-k-tail --compare-separate-k-tail --llvm-bin "$LLVM_BIN" --llvm-config "$LLVM_CONFIG" \
  --output "$out/gfx90a-gap-k0" --jobs 4 --generation-rounds 5 &&
check_gap_images gfx90a-gap-k0 &&
python3 -B bench/gfx90a.py run --batch-timing --time-hipblaslt \
  --device "${HIP_DEVICE:-0}" --manifest "$out/gfx90a-gap-k0/manifest.json" \
  --case aligned --case k-tail --case k-tail-odd-a-stride --case k-tail-odd-b-stride \
  --warmups 10 --rounds 101 --output "$out/gfx90a-gap-k0-device"
```

For K1, keep the images and nine problems fixed across the three record
orders. The MI210 report found that the same-image control could still
differ after matching launch position. The old rotation kept each arm's
previous arm fixed within a round, and it loaded the repeated image into
a second HIP module.

For the standard fixture and original skewed order, first change the
launch order with separate module loads, then repeat with a shared
handle. The balanced order gives each arm every position and every
immediate predecessor equally often within complete rounds. The three
skewed orders use the shared handle. Compare one launch per event
interval with 32 per interval to test timing-boundary effects.
Keep the raw samples in the private run directory. Publish relative
comparisons with the hipBLASLt algorithm, revision and correctness result.
[Original position-matched comparisons](../k0-k1-gpu-shortlists-20261218/README.md#grouped-k1-at-the-same-launch-position)

```bash
(
  set -e
  python3 -B bench/k1-build-matrix.py --target gfx90a --backend-opt 2 --lto off \
    --compare-round64 --llvm-bin "$LLVM_BIN" --llvm-config "$LLVM_CONFIG" \
    --output "$out/gfx90a-gap-k1-images" --jobs 4 --generation-rounds 5
  check_gap_images gfx90a-gap-k1-images
  run_k1_gap() {
    local order=$1 launches=$2 label=$3
    shift 3
    local -a fixture=()
    if [[ $order != standard ]]; then
      fixture=(--skewed-records --skewed-order "$order")
    fi
    python3 -B bench/gfx90a-k1.py --target gfx90a --device "${HIP_DEVICE:-0}" \
      --manifest "$out/gfx90a-gap-k1-images/manifest.json" \
      "${fixture[@]}" --launches-per-sample "$launches" \
      --warmups 10 --rounds 104 --output "$out/gfx90a-gap-k1-$label" "$@"
  }
  run_k1_gap standard 1 standard-rotating-separate
  run_k1_gap standard 1 standard-balanced-separate --balanced-order
  run_k1_gap standard 1 standard-balanced-shared --balanced-order --share-module
  run_k1_gap original 1 rotating-separate
  run_k1_gap original 1 balanced-separate --balanced-order
  for order in original largest-first smallest-first; do
    for launches in 1 32; do
      run_k1_gap "$order" "$launches" "$order-$launches" --balanced-order --share-module
    done
  done
)
```

Each benchmark verifies correctness before timing. K1 also checks outputs
after timing. In each K1 receipt compare the position-matched interval
against hipBLASLt and the duplicate baseline before interpreting a
difference.
