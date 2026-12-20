# gfx1250 GridBased grouped GEMM device comparison

The LLVM image removes 64 KiB of fixed LDS and reduces the linked VGPR count from 141 to 103. CPU replay shows that it also issues far more vector-memory instructions. The paired HIP command checks the native and LLVM outputs before timing either image. Hardware timing is pending.

Both images use the pinned K/N HSS row 1 contract. A is contiguous along K, B is contiguous along N, and C/D are FP32. The 32×32 tile uses four wave32 waves, 128 threads, DepthU256 and prefetch 2. The 144-byte version 3 launch segment carries either packed or external records. Both images receive the same operands, strides, alpha and beta, and the same workgroup mapping and stagger words.

| CPU replay case | Arm | WMMA | Vector memory | LDS | Total wave instructions |
|---|---|---:|---:|---:|---:|
| Aligned, two K1024 records | Pinned writer | 256 | 56 | 1,072 | 9,492–9,532 |
| Aligned, two K1024 records | LLVM, LTO on and off | 256 | 8,320 | 0 | 106,160–106,516 |
| Batched M31 N29 K513, strided edges | Pinned writer | 192 | 152 | 912 | 9,912–9,952 |
| Batched M31 N29 K513, strided edges | LLVM, LTO on and off | 136 | 4,240 | 0 | 59,392–59,512 |

Ranges cover both argument routes and both LLVM builds where applicable. The malformed LLVM GSU2 control issues eight scalar header loads, zero vector-memory, WMMA or LDS instructions, and preserves all 2,544 output slots in each route. Both images use zero fixed scratch. Their SGPR counts are 72 native, 84 with LTO off, and 66 with LTO on. These are instruction and resource measurements. [Full CPU receipts](gfx1250-gridbased-grouped-instructions.tsv)

The deeper CPU fixture uses positive dyadic alpha and beta. An initial negative-coefficient variant gave `+0` in both kernels where the scalar host formula gave `-0`. The final fixture retains byte comparison and uses a second distinct coefficient pair to avoid a signed-zero-only failure.

## Run on gfx1250

Build `generator-llvm-ordinary` twice from the same revision with ROCm 7.2.4 LLVM 22 and `TL_ENABLE_LLVM_LTO` `OFF` and `ON`. Keep the LLVM ordinary path and LDS pilot enabled, AMDGPU backend optimization at `2`, and `TL_LLVM_GFX1250_K1_STAGING=scalar`. Use host Clang 20.1.2 for the benchmark executable. The script records its host and device compiler versions and verifies the two repeated assembly, object and code object outputs within each LTO build.

Set `ORIGINAL_HSACO` to the pinned row-1 image prepared below. The environment's selected visible device must report `gfx1250`.

```sh
export ORIGINAL_HSACO=/absolute/path/to/original.hsaco
export GENERATOR_LTO_OFF=/absolute/path/to/build-off/generator-llvm-ordinary
export GENERATOR_LTO_ON=/absolute/path/to/build-on/generator-llvm-ordinary
bash projects/hipblaslt/tensilelite-codegen/bench/run-gfx1250-gridbased-grouped.sh
RUN_TIMING=1 bash projects/hipblaslt/tensilelite-codegen/bench/run-gfx1250-gridbased-grouped.sh
```

The first command completes only correctness. In the second command both LTO builds must pass before the first timing run. The runner alternates original-first and LLVM-first across matched rounds. It resets D before each event interval, then checks the actual timed results against CPU GEMM, including D padding, allocation guards and unchanged grouped arguments. The runner publishes samples only after final verification. The timed workloads each launch two workgroups. The receipt measures these small launches and gives no full-device throughput result.

The strict HIP host build passed locally. A mock exercised the actual packed and external record bytes, alternating order, and all 16 samples in two rounds. Injected output, argument-record, boundary, wrong-device, during-timing and post-timing failures emitted no samples. A physical GPU run is still needed for hardware correctness and timing.

## Compare all four LLVM staging profiles

Use the same pinned writer image as the single-pair run. Supply two existing CMake builds per profile, one with device LTO `OFF` and one with `ON`. Build each profile from the code with the complete-depth and cooperative-A changes applied.

| Profile | `TL_LLVM_GFX1250_K1_STAGING` | `TL_LLVM_GFX1250_K1_COOPERATIVE_A` |
|---|---|---|
| `scalar` | `scalar` | `OFF` |
| `direct` | `wide-transpose` | `OFF` |
| `b-only` | `wide-lds-transpose` | `OFF` |
| `a-plus-b` | `wide-lds-transpose` | `ON` |

Keep the LLVM ordinary build, LDS pilot, LLVM SDK, host compiler and backend optimization level consistent across the builds. The manifest takes CMake build directories containing `CMakeCache.txt` and `generator-llvm-ordinary`.

Set `TL_LLVM_GFX1250_K1_TENSOR_DMA=off` for those four builds. To add Tensor DMA to the same comparison, build one or more of these profiles in both LTO modes. Each requires the scalar software staging setting, cooperative A off and the ROCm LLVM SDK containing the Tensor DMA intrinsics. Only the verified K/N HSS row uses the DMA selection. Edges, incomplete DepthU and ineligible addresses use the scalar readers.

| Optional matrix profile | `TL_LLVM_GFX1250_K1_TENSOR_DMA` | LDS | Transfer per full tile |
| --- | --- | ---: | --- |
| `tensor-b-step` | `b-step` | 2 KiB | One 32×32 B panel per WMMA step |
| `tensor-b-depth` | `b-depth` | 16 KiB | One 32×256 B panel per DepthU |
| `tensor-ab-depth` | `ab-depth` | 32 KiB | One 256×32 A and one 32×256 B panel per DepthU, then one shared wait |
| `tensor-ab-depth-loop` | `ab-depth-loop` | 32 KiB | Same two panels and wait, with all eight WMMA steps in one loop iteration |

```sh
component=projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/original.hsaco
printf '%s\t%s\t%s\n' \
  profile lto build \
  scalar off /absolute/build/scalar-off \
  scalar on /absolute/build/scalar-on \
  direct off /absolute/build/direct-off \
  direct on /absolute/build/direct-on \
  b-only off /absolute/build/b-only-off \
  b-only on /absolute/build/b-only-on \
  a-plus-b off /absolute/build/a-plus-b-off \
  a-plus-b on /absolute/build/a-plus-b-on > builds.tsv

bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --staging-matrix builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --staging-matrix builds.tsv
```

Append the optional tensor profile rows to the manifest using the same `profile<TAB>lto<TAB>build` format. Include both `off` and `on` rows for every selected profile. The script records the CMake settings and hashes, host compiler, AMD device compiler, assembler, linker, runner, generator and code objects. It checks the build modes, repeat output, fixed LDS size, direct-transpose instruction, and the expected Tensor DMA loads and waits. Every selected native/LLVM pair must pass both packed and external verification before timing begins. Each timed invocation uses the same prepared files, alternates which arm launches first, and checks output and guards. Timed files appear together under `timing/<profile>/<lto>/time.tsv` after the last pair passes. Compare each candidate to its own native samples within the same LTO, fixture and argument route.

Include both `tensor-ab-depth` and `tensor-ab-depth-loop` to compare their reduction schedules. Use the existing command for the two-workgroup cases and `--throughput` for 192 workgroups. In the packed CPU replay of the larger case, changing to the whole-DepthU loop reduced wave instructions from 2,904,960 to 1,027,200 with LTO off and from 2,946,048 to 1,036,032 with LTO on. Both modes use 32 KiB of LDS. The new loop reports 110/109 VGPRs and 12/26 SGPR spills with LTO off/on. Its scalar-register spill instructions did not execute in that aligned replay, and the image uses zero private scratch. GPU timing determines the performance effect.

```sh
printf '%s\t%s\t%s\n' \
  tensor-ab-depth off /absolute/build/ab-depth-off \
  tensor-ab-depth on /absolute/build/ab-depth-on \
  tensor-ab-depth-loop off /absolute/build/ab-depth-loop-off \
  tensor-ab-depth-loop on /absolute/build/ab-depth-loop-on >> builds.tsv

RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --staging-matrix builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --throughput --staging-matrix builds.tsv
```

Local testing used the real device artifacts with the HIP mock. Verification-only mode ran eight checks and zero timings. The full mock published eight timing receipts after all verification. A guard fault in the last verification, a duplicate verification row, and a post-timing fault in the last pair each prevented timing publication. A mislabeled CMake build and a scalar binary supplied as direct transpose failed before the runner was invoked. Hardware measurements are pending.

## Measure a larger launch

Use `--throughput` to run two grouped records at K1024. The records are 256×384 and 384×256. Each uses 96 complete 32×32 tiles, giving 192 workgroups per launch on the 96-CU target. Both records have aligned, padded A/B strides and nonzero beta. A dispatch computes 196,608 FP32 outputs and 402,653,184 GEMM FLOPs using the conventional `2*M*N*K` count.

```sh
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --throughput --staging-matrix builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --throughput --staging-matrix builds.tsv
```

Omit `--staging-matrix builds.tsv` to use the two existing `GENERATOR_LTO_OFF` and `GENERATOR_LTO_ON` binaries. Omit `--throughput` to run the original two-workgroup cases. The throughput receipt requires the CPU expected values, output guards and packed or external argument records to match for both the pinned writer and every compiled arm before any timing starts. It verifies both arms again during sampling and after the timed run. For each profile, LTO setting and argument route, `throughput.tsv` reports the median launch time and effective TFLOP/s. All results appear under `timing/` only after the entire selected cohort passes.

## Compare one and two Tensor DMA banks

Configure an additional LTO-off and LTO-on pair with `TL_LLVM_GFX1250_K1_TENSOR_DMA=ab-depth-overlap`. Use the same LLVM SDK and scalar staging configuration as `ab-depth-loop`. Include both options in `builds.tsv` and time the same workloads on the same device.

```sh
printf '%s\t%s\t%s\n' \
  tensor-ab-depth-overlap off /absolute/build/ab-depth-overlap-off \
  tensor-ab-depth-overlap on /absolute/build/ab-depth-overlap-on >> builds.tsv

RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --throughput --staging-matrix builds.tsv
```

The second bank allows wave 0 to issue the next A+B transfers before the current bank's eight WMMA steps. The producer waits afterward, then all waves publish the new bank and release the old one. Both modes preserve the same launch packet and arithmetic. The two-bank model run doubles the allocation from 32 to 64 KiB, halves barrier signals from 6,144 to 3,072 and uses the same 1,536 tensor transfers and 768 waits. The packed CPU trace adds 5.0% wave instructions with LTO off and 6.2% with LTO on. The external trace adds 5.0% and 6.2%. Both profiles use 110/109 VGPRs with LTO off/on and execute no lane spills on this fixture. Hardware timing and occupancy remain open.

The optional rocJitsu CTest uses the race plugin and buffer bounds on both argument routes. It checks exact panel addresses, per-wave publication, producer-only waits, mixed and high-address cases, and K tails. Mutations for missing waits, missing publication and early bank reuse must report LDS races. An independently shifted tensor source must fail the numerical or address check.

## Prepare the pinned writer image

Use a separate writer checkout at `e5f73a02845b4d3458fb4cf7c590de2e0357948c` and its Python environment with the pinned rocisa extension. This requires the same writer dependencies and ROCm SDK used to build the other pinned reference images. Set `WRITER_TREE` and optionally `WRITER_PYTHON`, `LLVM_BIN`, `ROCM_PATH` and `REFERENCE_DIR`. The source solution UID is `0uU7R8r7V1mE`.

```sh
set -euo pipefail
: "${WRITER_TREE:?Set WRITER_TREE to the pinned rocm-libraries checkout}"
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
python=${WRITER_PYTHON:-python3}
work=${REFERENCE_DIR:-$(mktemp -d)}
mkdir -p "$work"
test "$(git -C "$WRITER_TREE" rev-parse HEAD)" = e5f73a02845b4d3458fb4cf7c590de2e0357948c
writer="$WRITER_TREE/projects/hipblaslt/tensilelite"
catalog="$WRITER_TREE/projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx1250/gfx1250/GridBased/gfx1250_Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HA_S_SAV_UserArgs.yaml"
printf '1c6b5e0a7870ba990052aad6b049beb3907083f1047c4a615ef7052ad3b02df6  %s\n' "$catalog" | sha256sum --check
printf '692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c  %s\n' "$writer/tensilelite/KernelWriterAssembly.py" | sha256sum --check
export PYTHONPATH="$writer:$writer/tensilelite/Tests:$writer/tensilelite/Tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}"
export PATH="$rocm/bin:$llvm:$PATH" ROCM_PATH="$rocm" PYTHONHASHSEED=0
"$python" -B - "$catalog" "$work" <<'PY'
from pathlib import Path
import re
import sys
from tensilelite.Common import Architectures

Architectures.SUPPORTED_ISA = [(12, 5, 0)]
import codegen_harness as harness
from tensilelite.Common.Types import DebugConfig
from tensilelite.create_library.run import generateKernelObjectsFromSolutions
from tensilelite.KernelWriterAssembly import KernelWriterAssembly

catalog, work = map(Path, sys.argv[1:])
with harness._isolated_globals():
    solution, = (item for item in harness._solutions_from_logic_unguarded(catalog)
                 if item['SolutionIndex'] == 1)
    kernel, = generateKernelObjectsFromSolutions([solution])
    assert kernel['SolutionUID'] == '0uU7R8r7V1mE'
    printer = KernelWriterAssembly(harness.get_assembler(), DebugConfig())
    _, assembly, error = harness.emit_one_kernel(printer, kernel, canonical=False)
    assert assembly and not error
(work / 'original.s').write_text(assembly)
normalized, count = re.subn(r'^(v_cvt_f32_f16 +v\d+, +v\d+)\.l(?=\s)', r'\1', assembly, flags=re.M)
assert count == 2
(work / 'normalized.s').write_text(normalized)
PY
printf 'a0c130e85d524564463ad448bfcfea8cdd68aca34eb5225ad258ba27ec4a2b71  %s\n' "$work/original.s" | sha256sum --check
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$work/normalized.s" -o "$work/original.o"
"$llvm/ld.lld" -shared --no-undefined "$work/original.o" -o "$work/original.hsaco"
printf 'eafdb804d742e278f67f9c91801b2646e1e5ed2d345c74f6b0807c971c4a80cc  %s\n' "$work/original.hsaco" | sha256sum --check
```
