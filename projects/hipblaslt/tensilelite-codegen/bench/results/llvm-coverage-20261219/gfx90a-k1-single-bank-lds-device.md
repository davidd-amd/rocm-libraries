# MI210 single-bank LDS comparison

The LLVM single-bank variants save 32,768 bytes of LDS per workgroup for two DepthU64 grouped kernels. This experiment measures the effect on the MI210 using the pinned native kernel, the current two-bank LLVM kernel and the opt-in one-bank LLVM kernel. GPU measurements are pending.

| Pinned HHS compact kernel | Source row | Native LDS | LLVM default LDS | LLVM single-bank LDS |
| --- | ---: | ---: | ---: | ---: |
| 128×16 | 123 | 23,040 B | 52,736 B | 19,968 B |
| 16×128 | 170 | 23,040 B | 55,424 B | 22,656 B |

HHS uses FP16 A, B, C and D with FP32 accumulation. Both comparisons use K-contiguous A and B, MFMA16, DepthU64, WGM8, XCC1, scalar alpha/beta, one split and a 256-thread workgroup. The runner takes the XCC chunk size from the HIP device's reported compute-unit count. For the 104-CU MI210 it places `0x1a010008` at bytes 8–11 of the 104-byte kernarg. Packed records are 88 bytes after their workgroup-start table. External records have a 196-byte stride.

## Build and verify on MI210

Use host Clang 20.1.2 and ROCm 7.2.4 AMD Clang 22.0.0git at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. Install the corresponding HIP and hipBLASLt development packages. Set `HIPBLASLT_ROOT` if hipBLASLt is installed outside the HIP runtime prefix.

Rebuild the two native code objects from the writer at ROCm Libraries commit `e5f73a02845b4d3458fb4cf7c590de2e0357948c`. A writer worktree at that revision and its Python 3.11 rocIsa installation are required for this step. If you already have the pinned images, set the two `ORIGINAL_*` variables and go to the verification command.

```bash
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
source=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HHS_BH_GG.yaml
stage=$(mktemp -d)
git -C "$repo" show "$pin:$logic/$source" >"$stage/catalog.yaml"

export LLVM_SDK=/opt/rocm-7.2.4
export ROCM_PATH=/opt/rocm
export CXX=/usr/bin/clang++-20
export HIP_DEVICE=0
llvm="$LLVM_SDK/lib/llvm/bin"
writer="$WRITER_TREE/projects/hipblaslt/tensilelite"
helper="$component/bench/rebuild-mi210-row138-native.py"
(
  cd "$stage"
  export HIP_PATH="$LLVM_SDK" ROCM_PATH="$LLVM_SDK"
  export PATH="$LLVM_SDK/bin:$llvm:$PATH"
  export PYTHONPATH="$writer:$writer/Tensile/Tests/unit/characterization/_codegen:$ROCISA_SITE"
  export PYTHONDONTWRITEBYTECODE=1 PYTHONHASHSEED=0
  python3.11 "$helper" "$stage/catalog.yaml" "$llvm" "$stage/128x16" --row 123
  python3.11 "$helper" "$stage/catalog.yaml" "$llvm" "$stage/16x128" --row 170
)
export ORIGINAL_128X16="$stage/128x16/original.hsaco"
export ORIGINAL_16X128="$stage/16x128/original.hsaco"
export PINNED_CATALOG="$stage/catalog.yaml"
bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
```

The recipe checks the pinned catalog and original images, then builds the generator with device LTO off and on. It generates and independently regenerates both LLVM arms, compares their assembly, assembler object and linked code object, and checks the original's launch metadata against each LLVM image. `PREPARE_ONLY=1` stops after that CPU preparation. `GENERATOR_OFF` and `GENERATOR_ON` can supply prior builds with the same toolchain and build flags. The recipe records their hashes and the benchmark executable hash.

Each cohort verifies both routes for all three images against a CPU GEMM. The small fixture has three asymmetric records with M/N edges, K=63/65/195, odd strides, nonzero beta and a batched record. The aligned timing fixture puts eight records of K=128 in one launch, 32 workgroups per record and 256 workgroups total. The output and its padding and guards must agree, and input records must remain unchanged.

## Run timing once correctness passes

```bash
WARMUPS=6 ROUNDS=18 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The timing recipe verifies all four shape/LTO cohorts before it creates any timing samples. Each cohort independently repeats verification, rotates through all six arm orders, verifies each timed sample and runs a final postcheck before it publishes samples. Only the aligned case is timed. The output directory contains input, executable and code-object identities, the actual device and driver, and per-arm GPU event durations in microseconds per launch for each route. Keep each tile shape, LTO setting and argument route separate when comparing paired samples. This direct module comparison uses the specified native image. Installed hipBLASLt heuristic selection is a separate comparison.

## Compare 64-bit LDS publication

The four-arm option keeps the pinned native, default LLVM and scalar single-bank LLVM arms and adds `write64`. The new arm keeps the existing LDS bank and global-load semantics. It groups four predicated FP16 values into an 8-byte LDS write. CPU replay of the aligned fixture counted 18,432 LDS writes, down from 73,728 in the scalar single-bank arm and equal to the native count.

```bash
WRITE64=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
WRITE64=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The new configuration regenerates and checks its pinned image for each shape and LTO mode. The four-arm comparison uses a 12-round cycle with balanced arm positions and predecessors. Every image must pass both routes before timing, and results publish after the per-sample checks and postcheck. Omitting `WRITE64` selects the original three-arm recipe.

## Compare guarded 64-bit A loads

Set `WIDE_A=1` to compare native, default two-bank LLVM, scalar-global single-bank `write64`, and guarded wide-A `write64`. The shared benchmark verifies both routes for each arm and both LTO builds. This mode times K128 and K256 separately. Each aligned launch contains eight records and 256 workgroups.

```bash
WIDE_A=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
WIDE_A=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

Use one comparison option at a time. Omitting comparison options selects the three-arm LDS comparison. Use `WRITE64=1` for the original four-arm comparison that includes scalar single-bank LDS. See the [wide-A CPU evidence](gfx90a-k1-wide-a-write64.md) for eligibility, wave counts and resource metadata.

## Compare K-contiguous B in LDS

Set `K_MAJOR_B=1` to compare native, default two-bank LLVM, wide-A write64 and wide-A+B with K-contiguous B staging in LDS. The four-arm scheduler shares the K128 and K256 workloads with `WIDE_A=1`. A verify-only launch also checks that an unlaunched record keeps its entire D allocation and that a B address aligned to 8 bytes yields the expected result.

```bash
K_MAJOR_B=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
K_MAJOR_B=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

Choose one comparison option per invocation. The [K-contiguous B report](gfx90a-k1-k-major-b.md) explains the address layout and the difference between the 64-bit LLVM and 128-bit native LDS reads.

## Compare paired 128-bit LDS reads

Use `PAIRED_READ128=1` to compare native, default two-bank LLVM, K-contiguous B and the paired 128-bit LDS reader. It shares the K128, K256 and B+8-byte verification fixtures with `K_MAJOR_B=1`.

```bash
PAIRED_READ128=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
PAIRED_READ128=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

See the [paired LDS report](gfx90a-k1-paired-read128.md) for both LTO wave counts, LDS padding and the descriptor and note register values.

## Compare 32-bit panel offsets

Use `PAIRED_OFFSET32=1` to compare native, default two-bank LLVM, paired 128-bit LDS reads and paired reads with bounded 32-bit panel offsets. The pinned writer source, packet, K128/K256 inputs and B+8-byte correctness check are the same as in the paired LDS comparison.

```bash
PAIRED_OFFSET32=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
PAIRED_OFFSET32=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

Keep the shape, LTO mode, K size and packet route in each comparison. The [panel offset report](gfx90a-k1-paired-offset32.md) gives the eligibility rules, instruction counts and code size trade-off. It includes CPU replay of the full-address fallback.

## Compare a four-element output loop

Use `UNROLL_OFFSET32=1` for native, default two-bank LLVM, counted offset32 and unrolled offset32. Both offset32 arms use the same panel queue, reduction, and addresses. The unrolled arm gives LLVM four compile-time output slots per fragment and separately guards each column.

```bash
UNROLL_OFFSET32=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
UNROLL_OFFSET32=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

Both LTO modes and packet routes run the asymmetric, no-write prefix, K128 and K256 checks before timing. The matched K128 and K256 timings use the same balanced four-arm schedule. See the [output loop report](gfx90a-k1-output-unroll.md) for the IR, instruction counts and code resources.

## Compare fragment accumulator PHIs

Use `FRAGMENT_PHI=1` for native, default two-bank LLVM, unrolled offset32 and unrolled offset32 with separate accumulator PHIs per MFMA fragment. Both new arms use the existing LDS layout and output loop.

```bash
FRAGMENT_PHI=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
FRAGMENT_PHI=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The [fragment PHI report](gfx90a-k1-fragment-phi.md) gives the loop representation, register metadata and replay counts. Timing uses the four-arm matched schedule and publishes only after the final correctness check.

## Compare prefetch register rotation

Use `ROTATE_QUEUE=1` to compare native, default two-bank LLVM, fragment PHI and fragment PHI with alternating prefetch registers. Both generated alternatives use the same legal staging inputs, launch records and epilogue.

```bash
ROTATE_QUEUE=1 bash "$component/bench/mi210-k1-single-bank-lds.sh" verify
ROTATE_QUEUE=1 ROUNDS=12 WARMUPS=6 LAUNCHES=20 \
  bash "$component/bench/mi210-k1-single-bank-lds.sh" time
```

The [queue rotation report](gfx90a-k1-rotate-queue.md) gives the copy sites, issued instructions and register and code-size cost. The timing mode verifies every arm and packet route before the first timing sample. It checks each sample and the final output before publication.

## Local evidence

The strict HIP host build used real ROCm headers and libraries. Freshly rebuilt native code objects matched the pinned hashes. Both LLVM arms repeated exactly through assembly and link for each shape and LTO mode. Bounds-checked rocJitsu replay ran both freshly rebuilt native images and all eight LLVM images with the same logical fixtures, 104-CU workgroup word and both launch routes. It checked 26,740 and 25,844 asymmetric outputs for the two shapes, plus 524,288 aligned outputs per image and route. All results and padding matched the independent CPU GEMM. The HIP mock asserted launch packet bytes, record sizes, workgroup indices and FP16 output bytes. In six-round mock runs all arms appeared twice in each position and all six directed inside-round predecessor pairs appeared twice. Injecting a wrong output in preflight, during a sample or during postflight prevented any samples from being published. Mock event times only exercise the host control flow.
