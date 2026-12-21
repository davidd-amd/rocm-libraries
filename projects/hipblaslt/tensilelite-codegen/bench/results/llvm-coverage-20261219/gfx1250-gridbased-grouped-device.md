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

## Compare the K/K HSS row

The K/K comparison uses the same 32×32 tile and 128-thread grouped launch with B stored K-contiguously. It targets source UID `0uU7R9DgDFAo` and uses the K/K writer image from the capture instructions below. K/K has a separate CMake option, `TL_LLVM_GFX1250_K1_KK_TENSOR_DMA`, with `off`, `ab-depth-loop` and `ab-depth-overlap`. Build each arm with device LTO off and on under the pinned SDK and scalar software staging. The existing `TL_LLVM_GFX1250_K1_TENSOR_DMA` setting continues to control K/N.

```sh
printf '%s\t%s\t%s\n' \
  kk-scalar off /absolute/build/kk-scalar-off \
  kk-scalar on /absolute/build/kk-scalar-on \
  kk-tensor-ab-depth-loop off /absolute/build/kk-ab-depth-loop-off \
  kk-tensor-ab-depth-loop on /absolute/build/kk-ab-depth-loop-on \
  kk-tensor-ab-depth-overlap off /absolute/build/kk-ab-depth-overlap-off \
  kk-tensor-ab-depth-overlap on /absolute/build/kk-ab-depth-overlap-on > builds-kk.tsv

export ORIGINAL_HSACO=/absolute/reference/kk/original.hsaco
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kk --staging-matrix builds-kk.tsv
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kk --throughput --staging-matrix builds-kk.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kk --throughput --staging-matrix builds-kk.tsv
```

Add `RUN_TIMING=1` to the small-workload command to time its aligned and edge cases. The small comparison also verifies device-supplied alpha with a deliberately different host alpha on both argument routes. The runner checks the layout-specific native and generated code object hashes, the CMake mode, LTO, and both argument routes before publishing any timing receipt. This matters because the K/N and K/K generated ELF symbols share a name. Both K/K fixture sizes passed the CPU-backed HIP mock, including label, image and LTO rejections. Physical-device timing is pending.

## Compare the two HHS rows with FP16 output

Use `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA=ON` to enable the single-bank A+B DepthU loop for the two pinned HHS rows. The same build with the option off provides the scalar control. Each uses the same 32×32 tile, launch packet and FP16 operand staging as its corresponding HSS row. The HHS epilogue keeps host alpha, applies an optional scale vector and stores FP16 D. Its device check compares actual FP16 bytes, guards and records in packed and external modes, including an active mixed epilogue and a zero-alpha record with null A/B/C pointers. A K/N run uses UID `0uU7R8qEiOva`; a K/K run uses UID `0uU7R9Ct4IdU`.

Build the scalar and single-bank versions with device LTO off and on using ROCm 7.2.4 LLVM 22. Keep scalar software staging, cooperative A off and the same compiler settings. Capture the original with `WRITER_PRECISION=hhs` and the corresponding layout in the following section. Supply the published build directories and native image.

```sh
component=projects/hipblaslt/tensilelite-codegen
layout=kn # For K/K, use kk and its native image.
flags=(--hhs)
if [[ $layout == kk ]]; then flags=(--kk --hhs); fi
export ORIGINAL_HSACO=/absolute/reference/hhs-layout/original.hsaco
printf '%s\t%s\t%s\n' \
  "$layout-hhs-scalar" off /absolute/build/hhs-scalar-off \
  "$layout-hhs-scalar" on /absolute/build/hhs-scalar-on \
  "$layout-hhs-tensor-ab-depth-loop" off /absolute/build/hhs-loop-off \
  "$layout-hhs-tensor-ab-depth-loop" on /absolute/build/hhs-loop-on > hhs-builds.tsv

bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "${flags[@]}" --staging-matrix hhs-builds.tsv
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "${flags[@]}" --throughput --staging-matrix hhs-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "${flags[@]}" --throughput --staging-matrix hhs-builds.tsv
```

The launcher requires the pinned HHS writer and the exact generated image for the chosen layout, option and LTO mode. The throughput run checks the mixed epilogue alongside the 192-workgroup fixture before and after alternating timing samples. On the matched CPU replay the HHS loop uses 32 KiB of LDS and issues 1.05–1.06 million wave instructions for either layout. The scalar LLVM arms issue 9.17–10.29 million, and the pinned writers issue 0.83–0.95 million. The loop reserves 109–110 VGPRs for K/N and 90 for K/K, with 106–107 SGPRs and no private scratch. Physical device correctness and timing are pending.

## Compare the M/K and M/N HSS rows

`TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA=ON` selects the shared single-bank A+B loop for M/K UID `0uU7R8YxvjlF` and M/N UID `0uU7R8HRxB9P`. Both rows use host alpha, optional vector scaling and FP32 C/D. M/K uses a transposing LDS read for A and a direct K-contiguous read for B. M/N uses the transposing LDS reader for both operands. The option defaults to off and the tested rows still use scalar reads when the tile, depth, pitch or addresses make Tensor DMA ineligible.

Build the scalar and Tensor DMA versions with device LTO off and on under the same ROCm 7.2.4 LLVM 22 settings and scalar software staging. Capture the matching HSS writer image below using `WRITER_LAYOUT=mk` or `WRITER_LAYOUT=mn`. The launcher checks the exact writer and each generated image for the selected layout and LTO, before it runs the packed and external routes.

```bash
component=projects/hipblaslt/tensilelite-codegen
layout=mk
export ORIGINAL_HSACO=/absolute/reference/mk-hss/original.hsaco
printf '%s\t%s\t%s\n' \
  "$layout-scalar" off /absolute/build/m-a-scalar-off \
  "$layout-scalar" on /absolute/build/m-a-scalar-on \
  "$layout-tensor-ab-depth-loop" off /absolute/build/m-a-loop-off \
  "$layout-tensor-ab-depth-loop" on /absolute/build/m-a-loop-on > m-a-builds.tsv

bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "--$layout" --staging-matrix m-a-builds.tsv
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "--$layout" --throughput --staging-matrix m-a-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "--$layout" --throughput --staging-matrix m-a-builds.tsv
```

Use `layout=mn` and the pinned M/N HSS writer image to compare that row. The same runner checks host alpha, scaling, FP16 and FP32 bias, activation and a record with null A/B/C alongside the 192-workgroup fixture. It checks exact output bytes, unchanged packed or external records, D padding and allocation guards before and after timing. Physical device correctness and timing remain pending.

On the 192-workgroup K1024 CPU replay, both layouts produced 196,608
exact D values and preserved 4,528 padding slots. The single-bank
loop uses 32 KiB of LDS in place of the writer's 64 KiB. The M/K row
uses 91–92 VGPRs and the M/N row uses 110–111 VGPRs. The native rows
use 141. LLVM reports some SGPR spills in both variants. No lane-spill
instructions executed on this aligned fixture.

| Layout | Scalar LLVM wave issues | Tensor DMA wave issues | Pinned writer wave issues |
| --- | ---: | ---: | ---: |
| M/K | 10.23–10.27 million | 1.03–1.04 million | 0.95 million |
| M/N | 11.39–11.42 million | 1.02–1.04 million | 0.91 million |

The separate guarded replay also checks both tensor-copy footprints
and both halves of each LDS operand read. Deleting a wait or
publication barrier produces a race. Changing an operand address
produces a D mismatch.

## Compare the 256×128 K/N HSS row

The pinned row 0 uses four waves, 128 threads, DepthU128 and 8×4 WMMA fragments per wave. It retains the 29-field, 144-byte version 3 launch segment and supports the same packed and external records. The named scalar build uses zero fixed LDS. The opt-in A+B Tensor DMA build reuses the single-bank whole-DepthU staging loop with a 64 KiB A panel and a 32 KiB B panel. A tile with an incomplete panel or ineligible address uses the scalar path.

| CPU replay case | Pinned writer | LLVM scalar | LLVM A+B Tensor DMA |
|---|---:|---:|---:|
| Aligned, three workgroups | 33,976–34,036 | 318,420–346,648 | 172,912–196,376 |
| Edge and K tail, four workgroups | 113,320–113,400 | 240,522–250,209 | 239,237–249,995 |
| Mixed epilogue, six workgroups | 148,160–148,280 | 445,041–473,784 | 369,305–395,875 |

The table reports issued wave instructions across packed/external and LTO off/on where applicable. The aligned DMA variant still issues about **5.1–5.8×** the native instructions in the CPU model. The native image reserves 224 KiB of LDS and 894 VGPRs. The DMA images reserve 96 KiB and 712/711 VGPRs with LTO off/on, respectively, with no private scratch or VGPR spill. Physical correctness and timing remain to be measured on gfx1250.

Build the named request with ROCm 7.2.4 LLVM 22, backend optimization level 2, and scalar software staging. Make four builds. Keep `TL_LLVM_GFX1250_K1_COOPERATIVE_A=OFF` and `TL_LLVM_GFX1250_K1_TENSOR_DMA=off`. Use `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA=OFF` for the scalar pair and `ON` for the A+B DMA pair. Capture the row-0 reference below with `WRITER_LAYOUT=kn-row0 WRITER_PRECISION=hss`.

```sh
component=projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/row0/original.hsaco
printf '%s\t%s\t%s\n' \
  profile lto build \
  kn-row0-scalar off /absolute/build/row0-scalar-off \
  kn-row0-scalar on /absolute/build/row0-scalar-on \
  kn-row0-tensor-ab-depth-loop off /absolute/build/row0-dma-off \
  kn-row0-tensor-ab-depth-loop on /absolute/build/row0-dma-on > row0-builds.tsv
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0 --staging-matrix row0-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0 --staging-matrix row0-builds.tsv
```

The command checks the native and four LLVM image hashes, repeats assembly and linking, then compares exact FP32 D, padding, guards and grouped records for both routes. The mixed check covers bias in FP32 and FP16, vector scaling, ReLU/Clamp/None and an alpha-zero record with null A/B/C. A timing run alternates native/LLVM order for the aligned and edge fixtures, repeats correctness after timing, and publishes all samples only after the four pairs pass.

## Compare native WMMA orientation and guarded C/D vectors

The optional row-0 output experiment uses the source catalog's `SourceSwap: false`. With A then B at the WMMA call, a lane owns eight adjacent M rows in one N column. Its two four-FP32 C/D groups are contiguous in column-major storage. LLVM emits two 128-bit stores per fragment with no cross-lane exchange. The vector path requires a complete 256×128 tile, aligned D base and column pitch, aligned C base and pitch when beta reads C, and an epilogue with no scale, bias or activation. The same reduction feeds a scalar epilogue for other cases.

| Packed CPU replay | Original writer | LLVM DMA LTO off/on | LLVM DMA + vector output LTO off/on |
| --- | ---: | ---: | ---: |
| Aligned A/B and C/D, beta active | 33,976 | 172,912 / 196,304 | 39,568 / 37,916 |
| Aligned A/B, odd C/D pitches | 33,976 | 172,912 / 196,304 | 235,336 / 261,308 |
| Edge and K tail | 113,320 | 239,237 / 249,899 | 265,732 / 277,785 |
| Mixed epilogue | 148,160 | 369,305 / 395,731 | 478,722 / 509,047 |

These are modeled wave instruction counts. On aligned C/D, the new arm reduces load/store issue count from 3,072 to 768 each while keeping all 2,048 WMMAs. The new scalar fallback is more expensive with odd pitches and mixed epilogues. The candidate keeps 96 KiB fixed LDS and adds two VGPRs in each LTO mode. Linked size grows from about 107–109 KiB to 126–128 KiB. Physical correctness and performance are pending.

For the third arm, set both `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA=ON` and `TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT=ON` in matching builds with device LTO off and on. Add these entries to the four-build `row0-builds.tsv` from the preceding section.

```sh
printf '%s\t%s\t%s\n' \
  kn-row0-tensor-vector-output off /absolute/build/row0-vector-off \
  kn-row0-tensor-vector-output on /absolute/build/row0-vector-on >> row0-builds.tsv
bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0-vector-output --staging-matrix row0-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0-vector-output --staging-matrix row0-builds.tsv
```

All six builds must pass before any timing. The same paired runner verifies exact FP32 D, grouped records, D guards and padding on packed and external arguments. It verifies full aligned C/D with active beta, full odd C/D pitches, edges, mixed FP16/FP32 bias and activation, and beta zero with null C. It times the full aligned, odd-pitch and edge cases, then verifies every case again before publishing the group's samples.

## Compare spatial clipping and vector output on the 256×128 K/N HSS row

Use the pinned 256×128 DepthU128 row 0. The comparison isolates two independent settings. Spatial clipping bounds the transfer of the partial M/N/K panel and zero-fills the unused slots. Vector output widens C reads and D writes on complete tiles with eligible C/D bases and pitches. All four arms keep the same 96 KiB LDS allocation and the 144-byte launch packet.

Build each profile with device LTO off and on. Use scalar software staging, backend optimization level 2 and the same pinned SDK. Set `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA=ON` in all eight builds and choose the two additional switches below.

| Manifest profile | `TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL` | `TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT` |
| --- | --- | --- |
| `kn-row0-tensor-ab-depth-loop` | `OFF` | `OFF` |
| `kn-row0-tensor-vector-output` | `OFF` | `ON` |
| `kn-row0-tensor-clipped-spatial` | `ON` | `OFF` |
| `kn-row0-tensor-clipped-spatial-vector-output` | `ON` | `ON` |

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/row0/original.hsaco
printf '%s\t%s\t%s\n' \
  kn-row0-tensor-ab-depth-loop off /absolute/build/stock-off \
  kn-row0-tensor-ab-depth-loop on /absolute/build/stock-on \
  kn-row0-tensor-vector-output off /absolute/build/vector-off \
  kn-row0-tensor-vector-output on /absolute/build/vector-on \
  kn-row0-tensor-clipped-spatial off /absolute/build/clipped-off \
  kn-row0-tensor-clipped-spatial on /absolute/build/clipped-on \
  kn-row0-tensor-clipped-spatial-vector-output off /absolute/build/composed-off \
  kn-row0-tensor-clipped-spatial-vector-output on /absolute/build/composed-on > row0-spatial-builds.tsv
RUN_TIMING=0 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0-clipped-spatial --staging-matrix row0-spatial-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kn-row0-clipped-spatial --staging-matrix row0-spatial-builds.tsv
```

All eight builds and the pinned writer must pass exact FP32 D, grouped record, padding, and allocation guard checks on packed and external arguments. The four correctness fixtures cover aligned complete C/D, an aligned partial tile, odd C/D pitches with aligned A/B, and the existing odd A/B edge. Timing samples use the same aligned partial C/D fixture for every arm, then repeat the four correctness checks. The launcher publishes timing after every postcheck passes.

On the aligned partial case at M256×N129×K128, the CPU model checks 32,768 FP32 C/D cells accessed in 16-byte groups inside the complete tile and 256 accessed as four-byte scalars on the edge. The composed image issues four Tensor DMA transfers and zero-fills 16,256 slots without global requests. Packed modeled wave instructions for vector-only are 60,484/61,000 with device LTO off/on, and 30,898/31,624 for the composed arm. Physical GPU results are pending.

## Compare spatial clipping and vector output on the 256×128 M/N HSS row

Use the pinned M/N HSS GridBased row 0, UID `0uU7R8HRCwDc`. A is contiguous in M and B in N. The named 256×128 request reuses both guarded transposed LDS readers, the single-bank 96 KiB Tensor DMA loop and guarded 128-bit FP32 C/D. The packed and external launch records use the same v3 ABI as the K/N comparison.

Build the same named profile with device LTO off and on. Use ROCm 7.2.4 LLVM 22, scalar software staging, backend optimization level 2 and `TL_LLVM_GFX1250_K1_COOPERATIVE_A=OFF`. Enable `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA`, `TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL` and `TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT` in each build. Prepare the native image below using `WRITER_LAYOUT=mn-row0 WRITER_PRECISION=hss`.

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/mn-row0/original.hsaco
{
  printf 'profile\tlto\tbuild\n'
  printf '%s\t%s\t%s\n' \
    mn-row0-tensor-clipped-spatial-vector-output off /absolute/build/mn-off \
    mn-row0-tensor-clipped-spatial-vector-output on /absolute/build/mn-on
} > mn-row0-builds.tsv
RUN_TIMING=0 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --mn-row0-clipped-spatial --staging-matrix mn-row0-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --mn-row0-clipped-spatial --staging-matrix mn-row0-builds.tsv
```

Both builds check exact FP32 D, padding, guards and argument records for an aligned full tile, an aligned M edge and an odd A pitch that selects scalar staging. The paired timing compares the native and LLVM images on the aligned M257×N128×K128 fixture with both argument routes. Timing starts after both builds pass verification and publishes only after both postchecks pass.

| Packed CPU replay | Native wave instructions | LLVM LTO off/on | LLVM tensor transfers |
| --- | ---: | ---: | ---: |
| Full tile | 10,886 | 12,909 / 12,353 | 2 |
| Aligned M edge | 53,848 | 23,493 / 23,264 | 4 |
| Odd A pitch | Exact FP32 output | 87,064 / 88,558 | 0 |

The aligned M edge reads 65,664 in-range FP16 elements and zero-fills 32,640 A slots. The full tile performs 16-byte C/D accesses on 32,768 cells, and the edge uses four-byte accesses for 128 cells. The LLVM builds use 722/707 VGPRs and zero private scratch. Physical GPU results remain pending.

## Compare spatial clipping and vector output on the 256×128 M/K HSS row

Use the pinned M/K HSS GridBased row 0, UID `0uU7R8YyEzKH`. A is contiguous in M and B in K. The 96 KiB one-bank Tensor DMA loop reads A with transposed LDS operations and B with direct 16-byte LDS loads. Full tiles use guarded 128-bit FP32 C/D, and partial tiles use four-byte C/D.

Use the same build settings as the M/N row above with device LTO off and on. Enable all three 256×128 flags for paired Tensor DMA, spatial clipping and vector C/D. Prepare `ORIGINAL_HSACO` with `WRITER_LAYOUT=mk-row0 WRITER_PRECISION=hss` below.

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/mk-row0/original.hsaco
{
  printf 'profile\tlto\tbuild\n'
  printf '%s\t%s\t%s\n' \
    mk-row0-tensor-clipped-spatial-vector-output off /absolute/build/mk-off \
    mk-row0-tensor-clipped-spatial-vector-output on /absolute/build/mk-on
} > mk-row0-builds.tsv
RUN_TIMING=0 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --mk-row0-clipped-spatial --staging-matrix mk-row0-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --mk-row0-clipped-spatial --staging-matrix mk-row0-builds.tsv
```

The runner verifies exact FP32 D, padding, guards, and packed and external argument records for the full tile, the aligned M257×N128 and M256×N129 edges, and the odd A pitch fallback. All cases use K128 and active beta. It samples the two aligned edges. Both builds must pass their correctness checks before timing starts, and samples only publish after both postchecks pass.

| CPU replay case | Logical FP16 A/B reads | Zero-filled LDS slots | LLVM DMA transfers | LLVM direct B LDS reads |
| --- | ---: | ---: | ---: | ---: |
| Aligned M edge | 65,664 | 32,640 in A | 4 | 256 |
| Aligned N edge | 82,048 | 16,256 in B | 4 | 256 |
| Odd A pitch | Scalar operand staging | — | 0 | 0 |

The physical GPU comparison remains pending.

## Compare K-tail Tensor DMA on the K/N HHS row

Use the existing pinned K/N HHS row 1 writer image. The three LLVM variants use the same scalar staging and backend optimization settings. Build each with device LTO off and on.

| Manifest profile | `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA` | `TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K` |
| --- | --- | --- |
| `kn-hhs-scalar` | `OFF` | `OFF` |
| `kn-hhs-tensor-ab-depth-loop` | `ON` | `OFF` |
| `kn-hhs-tensor-ab-depth-loop-clipped-k` | `ON` | `ON` |

The clipped descriptor bounds the source using the remaining K elements from each panel origin. The fixed 256×32 A and 32×256 B LDS shapes, FP16 layout and consumer mapping stay the same. Tensor DMA zero-fills the remaining K slots. The guard still requires complete M/N tiles, aligned pitches and addresses, and a nonempty K panel. [AMD CDNA5 ISA, §§10.11.2 and 10.11.4](https://www.amd.com/content/dam/amd/en/documents/instinct-tech-docs/instruction-set-architectures/amd-instinct-cdna5-instruction-set-architecture.pdf#page=150)

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/kn-hhs/original.hsaco
comparison="$component/bench/run-gfx1250-gridbased-grouped.sh"
printf '%s\t%s\t%s\n' \
  kn-hhs-scalar off /absolute/build/scalar-off \
  kn-hhs-scalar on /absolute/build/scalar-on \
  kn-hhs-tensor-ab-depth-loop off /absolute/build/stock-off \
  kn-hhs-tensor-ab-depth-loop on /absolute/build/stock-on \
  kn-hhs-tensor-ab-depth-loop-clipped-k off /absolute/build/clipped-off \
  kn-hhs-tensor-ab-depth-loop-clipped-k on /absolute/build/clipped-on > clipped-k-builds.tsv
RUN_TIMING=0 bash "$comparison" --hhs --clipped-k --staging-matrix clipped-k-builds.tsv
RUN_TIMING=1 bash "$comparison" --hhs --clipped-k --staging-matrix clipped-k-builds.tsv
```

Each run verifies exact FP16 D bytes, guards, and packed and external records for all six builds before timing. The timed cases are M64×N64×K257 with two batches and the existing strided spatial edge. The K257 fixture pins an A pitch of 264 FP16 elements, B pitch of 64, and the original batch pitches. Batch zero uses clipped DMA. Batch one's B origin is misaligned and uses the scalar fallback. Every pair is checked again before the wrapper publishes any of the campaign's timing files.

The CPU replay verifies all 8,192 D elements and 944 untouched padding slots on the K257 fixture. The clipped path issues 16 transfers and eight waits and has 65,792 exact FP16 global element requests. The 65,280 remaining LDS slots are zero-filled. Stock LLVM uses the scalar fallback for the same input. The mixed seven-record check also covers K31, K289, odd or shifted source addresses, spatial edges, active epilogue fields and null inputs. Physical GPU timing remains pending.

## Compare spatially clipped Tensor DMA on the K/N HHS row

The spatial arm uses Tensor DMA for aligned tiles that cross the end of M or N. It describes the in-range rows and columns to the tensor unit, which zero-fills the rest of the fixed LDS panels. A panel origin at or past the end of M, N or K takes the scalar path. Misaligned pitches and operand bases also take the scalar path. Launch arguments, the 32 KiB LDS layout and the FP16 output stay the same.

Use the same six builds and pinned original image as in the K-tail comparison. Prepare a separate matrix so that those commands can still run. Add two builds with both `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA=ON` and `TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K=ON`, then set `TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL=ON` only in those two builds.

```bash
cp clipped-k-builds.tsv clipped-spatial-builds.tsv
printf '%s\t%s\t%s\n' \
  kn-hhs-tensor-ab-depth-loop-clipped-spatial off /absolute/build/spatial-off \
  kn-hhs-tensor-ab-depth-loop-clipped-spatial on /absolute/build/spatial-on >> clipped-spatial-builds.tsv
RUN_TIMING=0 bash "$comparison" --hhs --clipped-spatial --staging-matrix clipped-spatial-builds.tsv
RUN_TIMING=1 bash "$comparison" --hhs --clipped-spatial --staging-matrix clipped-spatial-builds.tsv
```

The runner verifies the full, aligned N-edge and aligned M/N-corner cases, and a mixed epilogue with odd pitches and null A/B/C. It checks packed and external records, exact FP16 D and padding for each candidate and the pinned writer. It times the two spatial cases only after all eight builds pass and publishes the campaign's timing files after their postchecks.

| Bounds-checked CPU fixture | Stock DMA wave instructions, LTO off/on | K-only wave instructions, off/on | Spatial wave instructions, off/on | Spatial in-range FP16 reads / zero-filled slots |
| --- | ---: | ---: | ---: | ---: |
| M64×N33×K256, aligned N edge | 38,892 / 38,860 | 38,724 / 38,500 | 19,782 / 19,674 | 49,664 / 15,872 |
| M33×N33×K257, aligned M/N corner | 69,127 / 69,179 | 57,184 / 56,883 | 25,615 / 25,555 | 33,924 / 97,148 |

The CPU replay observes 2 of 8 clipped A/B transfers at the N edge and 12 of 16 at the M/N corner. In both cases every recorded source element belongs to the intended matrix record. On the earlier full-spatial K257 fixture the count and footprint of the transfers are unchanged. A local boundary control that substitutes M, M+32, N and N+32 into the actual generated eligibility comparison observes zero tensor transfers, exact scalar output and unchanged D padding on both routes with both LTO settings. The spatial arm uses 110/109 VGPRs, 107/106 SGPRs and no private scratch. The device commands above collect hardware results.

## Compare spatially clipped Tensor DMA on the K/K HHS row

Use the pinned K/K HHS GridBased row 1 (UID `0uU7R9Ct4IdU`). Both tensor panels have K as the contiguous dimension. Their widths clip at K, and their heights clip at M and N respectively. The K/K mode uses the existing direct LDS reader and 32 KiB panel allocation. The scalar fallback keeps the existing checks for alignment and panel bounds.

| Manifest profile | `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA` | `TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL` |
| --- | --- | --- |
| `kk-hhs-scalar` | `OFF` | `OFF` |
| `kk-hhs-tensor-ab-depth-loop` | `ON` | `OFF` |
| `kk-hhs-tensor-ab-depth-loop-clipped-spatial` | `ON` | `ON` |

Build each profile with device LTO off and on and keep the same scalar staging and backend optimization settings. The K/K option requires HHS Tensor DMA. The K/N options can be left at their defaults.

```bash
export ORIGINAL_HSACO=/absolute/path/to/kk-hhs/original.hsaco
printf '%s\t%s\t%s\n' \
  kk-hhs-scalar off /absolute/build/kk-scalar-off \
  kk-hhs-scalar on /absolute/build/kk-scalar-on \
  kk-hhs-tensor-ab-depth-loop off /absolute/build/kk-stock-off \
  kk-hhs-tensor-ab-depth-loop on /absolute/build/kk-stock-on \
  kk-hhs-tensor-ab-depth-loop-clipped-spatial off /absolute/build/kk-clipped-off \
  kk-hhs-tensor-ab-depth-loop-clipped-spatial on /absolute/build/kk-clipped-on > clipped-kk-builds.tsv
RUN_TIMING=0 bash "$comparison" --kk --hhs --clipped-spatial --staging-matrix clipped-kk-builds.tsv
RUN_TIMING=1 bash "$comparison" --kk --hhs --clipped-spatial --staging-matrix clipped-kk-builds.tsv
```

The same runner verifies the pinned writer and the six builds on packed and external records. It checks exact FP16 D and padding with both edge fixtures, full tiles and the mixed epilogue. The two timed workloads use B pitches 256 and 264 FP16 elements. Every build passes correctness before timing begins, and timings are published only after all builds pass their postchecks.

| Bounds-checked CPU fixture | Stock DMA instructions, LTO off/on | Clipped DMA instructions, off/on | Native instructions | In-range FP16 reads / zero-filled slots |
| --- | ---: | ---: | ---: | ---: |
| M64×N33×K256 | 37,584 / 37,608 | 19,562 / 19,318 | 12,768 | 49,664 / 15,872 |
| M33×N33×K257 | 64,769 / 65,167 | 25,161 / 24,787 | 15,364 | 33,924 / 97,148 |

Forty CPU replays confirm tensor footprints, live B LDS slices, exact output and scalar fallback for odd B pitches, shifted A and null operands at alpha zero. The kernel uses 90 VGPRs and zero private scratch with either LTO setting. The device commands above collect hardware results.

## Compare spatially clipped Tensor DMA on the M/K and M/N HHS rows

One option covers the pinned M/K and M/N HHS GridBased rows (UIDs `0uU7R8YCvQG3` and `0uU7R8GcewIA`). Their A buffers store consecutive M elements. Both reuse the same clipping calculation with the existing B layout. The source descriptor clips each operand along K and its free axis. The fixed LDS panels, wave consumers and launch packet stay the same.

| Manifest profile suffix | `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA` | `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL` |
| --- | --- | --- |
| `hhs-scalar` | `OFF` | `OFF` |
| `hhs-tensor-ab-depth-loop` | `ON` | `OFF` |
| `hhs-tensor-ab-depth-loop-clipped-spatial` | `ON` | `ON` |

Build the same three profiles with device LTO off and on. Set scalar staging and the same backend optimization level as the original HHS comparison. Use the six builds for both layouts with the matching original images.

```bash
original_mk=/absolute/path/to/mk-hhs/original.hsaco
original_mn=/absolute/path/to/mn-hhs/original.hsaco
for layout in mk mn; do
  original=$original_mk
  if [[ $layout == mn ]]; then original=$original_mn; fi
  printf '%s\t%s\t%s\n' \
    "$layout-hhs-scalar" off /absolute/build/m-a-scalar-off \
    "$layout-hhs-scalar" on /absolute/build/m-a-scalar-on \
    "$layout-hhs-tensor-ab-depth-loop" off /absolute/build/m-a-stock-off \
    "$layout-hhs-tensor-ab-depth-loop" on /absolute/build/m-a-stock-on \
    "$layout-hhs-tensor-ab-depth-loop-clipped-spatial" off /absolute/build/m-a-clipped-off \
    "$layout-hhs-tensor-ab-depth-loop-clipped-spatial" on /absolute/build/m-a-clipped-on > "$layout-clipped-builds.tsv"
  ORIGINAL_HSACO=$original RUN_TIMING=0 bash "$comparison" "--$layout" --hhs --clipped-spatial --staging-matrix "$layout-clipped-builds.tsv"
  ORIGINAL_HSACO=$original RUN_TIMING=1 bash "$comparison" "--$layout" --hhs --clipped-spatial --staging-matrix "$layout-clipped-builds.tsv"
done
```

The shared suite verifies exact FP16 D, padding, and packed and external arguments for the pinned writer and all six builds. It covers a full tile, an aligned N edge, an aligned M/N corner with a K tail, and mixed epilogues. The runner times both aligned edge workloads after all correctness checks pass. It publishes timing files after every postcheck passes.

| Bounds-checked CPU fixture | Stock wave instructions, LTO off/on | Clipped off/on | Native |
| --- | ---: | ---: | ---: |
| M/K, M64×N33×K256 | 40,460 / 40,324 | 19,628 / 19,740 | 13,576 |
| M/K, M33×N33×K257 | 69,079 / 69,083 | 25,275 / 25,687 | 16,764 |
| M/N, M64×N33×K256 | 41,734 / 41,686 | 19,790 / 19,694 | 13,520 |
| M/N, M33×N33×K257 | 73,395 / 73,399 | 25,791 / 25,699 | 16,484 |

The guarded CPU replay confirms the source rectangles and zero-filled LDS slots for both layouts, and scalar fallback on odd pitches and shifted operands. The 32 KiB LDS allocation stays the same. M/K uses 92/91 VGPRs and M/N uses 111/110, matching their stock profiles in both LTO settings. Device correctness and timing can be collected with the commands above.

## Compare spatially clipped Tensor DMA on the four HSS layouts

The same paired Tensor DMA publisher and edge fixtures also cover the pinned K/N, K/K, M/K and M/N 32×32 HSS rows. All four use FP16 A/B and FP32 C/D. The C and D pointer types match their corresponding writer images. Clipping adjusts the valid source dimensions and retains the fixed 32 KiB LDS layout. The scalar fallback remains available for odd or shifted operands.

Build scalar, stock single-bank and clipped single-bank profiles with device LTO off and on. Set scalar staging and backend optimization 2 for all six builds. Leave the Tensor DMA switches at their defaults in the scalar pair. Set the single-bank switches in the stock and clipped pairs as shown below. Set `TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL=ON` only in the clipped pair.

| Layout | Single-bank setting |
| --- | --- |
| K/N | `TL_LLVM_GFX1250_K1_TENSOR_DMA=ab-depth-loop` |
| K/K | `TL_LLVM_GFX1250_K1_KK_TENSOR_DMA=ab-depth-loop` |
| M/K and M/N | `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA=ON` |

Use the pinned HSS original for the chosen layout. Set `layout` to `kn`, `kk`, `mk` or `mn`. The same six build directories can cover all four layouts when the stock and clipped pairs have all three listed switches enabled.

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
layout=kk
export ORIGINAL_HSACO=/absolute/path/to/kk-hss/original.hsaco
stem=
args=()
if [[ $layout != kn ]]; then stem="$layout-"; args=("--$layout"); fi
printf '%s\t%s\t%s\n' \
  "${stem}scalar" off /absolute/build/scalar-off \
  "${stem}scalar" on /absolute/build/scalar-on \
  "${stem}tensor-ab-depth-loop" off /absolute/build/stock-off \
  "${stem}tensor-ab-depth-loop" on /absolute/build/stock-on \
  "${stem}tensor-ab-depth-loop-clipped-spatial" off /absolute/build/clipped-off \
  "${stem}tensor-ab-depth-loop-clipped-spatial" on /absolute/build/clipped-on > hss-builds.tsv
RUN_TIMING=0 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "${args[@]}" --clipped-spatial --staging-matrix hss-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" "${args[@]}" --clipped-spatial --staging-matrix hss-builds.tsv
```

Each comparison checks exact FP32 D, padding, and packed and external records before and after the timed N-edge and M/N-corner cases. K/K adds a correctness case with the device scalar overriding the inline alpha and a zero device scalar with valid A/B and null C. The inline-alpha zero case keeps null A/B/C. The raw device-zero case with null A/B belongs to CPU replay because the packed host requires valid operands at nonzero K. The malformed null scalar case is checked only in the LLVM CPU replay. Physical GPU results are pending.

| Packed CPU corner, M33×N33×K257 | Original wave instructions | Stock LLVM off/on | Clipped LLVM off/on |
| --- | ---: | ---: | ---: |
| K/N | 16,748 | 68,974 / 69,026 | 25,462 / 25,402 |
| K/K | 15,476 | 64,870 / 64,982 | 25,072 / 24,762 |
| M/K | 16,748 | 68,926 / 68,930 | 25,122 / 25,534 |
| M/N | 16,468 | 73,242 / 73,246 | 25,638 / 25,546 |

The aligned corner checks 1,089 FP32 D outputs and 255 padding slots per launch. The new profiles issue 16 tensor transfers, of which 12 are clipped. They request 33,924 in-range FP16 elements and zero-fill the other 97,148 LDS slots. The device runner publishes samples only after every participating build passes its output and guard postcheck.

## Compare the M/K and M/N HHS rows

Use the same four builds for both layouts. Set `TL_LLVM_GFX1250_K1_STAGING=scalar`, `TL_LLVM_GFX1250_K1_COOPERATIVE_A=OFF` and `TL_LLVM_BACKEND_OPT_LEVEL=2` in each build. Set `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA=OFF` for the scalar pair and `ON` for the Tensor DMA pair. Build each pair with `TL_ENABLE_LLVM_LTO=OFF` and `ON`.

Set `layout=mk` for A contiguous in M and B in K, or `layout=mn` for A contiguous in M and B in N. Capture the corresponding writer image using `WRITER_LAYOUT=$layout` and `WRITER_PRECISION=hhs` in the recipe below. The wrapper checks the exact writer and generated image hashes for the selected layout and precision.

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
layout=mk
export ORIGINAL_HSACO=/absolute/path/to/mk-hhs/original.hsaco
comparison="$component/bench/run-gfx1250-gridbased-grouped.sh"
matrix="$layout-hhs-builds.tsv"
{
    printf 'profile\tlto\tbuild\n'
    printf '%s\t%s\t%s\n' \
      "$layout-hhs-scalar" off /absolute/build/scalar-off \
      "$layout-hhs-scalar" on /absolute/build/scalar-on \
      "$layout-hhs-tensor-ab-depth-loop" off /absolute/build/dma-off \
      "$layout-hhs-tensor-ab-depth-loop" on /absolute/build/dma-on
} > "$matrix"
RUN_TIMING=0 bash "$comparison" "--$layout" --hhs --staging-matrix "$matrix"
RUN_TIMING=1 bash "$comparison" "--$layout" --hhs --staging-matrix "$matrix"
RUN_TIMING=1 bash "$comparison" "--$layout" --hhs --throughput --staging-matrix "$matrix"
```

Repeat with `layout=mn` and its pinned `ORIGINAL_HSACO`. Verification checks exact FP16 D bytes, padding and allocation guards, and the packed and external argument records. Both the ordinary and 192-workgroup K1024 campaigns verify the mixed scale, bias and activation fixture and its null-C record. Timing starts after all four builds pass verification. Every timed pair rechecks correctness after sampling, and the wrapper publishes the complete cohort only after the last pair passes.

## Compare device-scalar alpha on the 256×128 K/K HSS row

The pinned K/K HSS GridBased row 0, UID `0uU7R9DfmUHf`, uses K-contiguous A and B. The named LLVM request uses the same 96 KiB single-bank Tensor DMA loop as the other 256×128 layouts, with direct LDS readers for both operands and guarded 128-bit FP32 C/D. The device scalar overrides inline alpha via the existing 144-byte, 29-field v3 packet.

Build both LTO modes using the same toolchain and settings as M/K. Set `TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA=ON` along with the three 256×128 options for Tensor DMA, spatial clipping and vector output. Use `WRITER_LAYOUT=kk-row0 WRITER_PRECISION=hss` in the capture block below.

```bash
component=/absolute/path/to/rocm-libraries/projects/hipblaslt/tensilelite-codegen
export ORIGINAL_HSACO=/absolute/path/to/kk-row0/original.hsaco
{
  printf 'profile\tlto\tbuild\n'
  printf '%s\t%s\t%s\n' \
    kk-row0-tensor-clipped-spatial-vector-output off /absolute/build/kk-off \
    kk-row0-tensor-clipped-spatial-vector-output on /absolute/build/kk-on
} > kk-row0-builds.tsv
RUN_TIMING=0 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kk-row0-device-alpha --staging-matrix kk-row0-builds.tsv
RUN_TIMING=1 bash "$component/bench/run-gfx1250-gridbased-grouped.sh" --kk-row0-device-alpha --staging-matrix kk-row0-builds.tsv
```

Verification covers full, M-edge and N-edge tiles with each alpha route. A device scalar of 0.5 overrides inline 55 and an active beta of 0.25 exercises C. The device-zero case passes valid A/B pointers and null C, since the packed host rejects null A/B for device alpha at nonzero K. The inline-zero case passes null A/B/C. Both write exact FP32 zeros and preserve D padding and guards. All checks exercise packed and external arguments. The wrapper pins the native and generated images and compares their launch metadata before the first HIP launch.

Two additional full-tile checks use device alpha and K129 or K257, with aligned A/B pitches of 136 or 264 FP16 elements. They check exact D, padding, guards and argument records on both routes before and after timing. CPU replay also checks each aligned LLVM DMA address and zero-filled slot in the final panel. The K129 and K257 fixtures run only for correctness.

The four timed fixtures use device alpha and K128. Each is verified before sampling, paired in both launch orders, and rechecked after the timed run. The wrapper publishes the two LTO receipts together only after both pass.

| Timed fixture | A/B pitch in elements | Packed native CPU wave issues | Packed LLVM CPU wave issues, LTO off/on |
| --- | ---: | ---: | ---: |
| Full 256×128 | 128 / 128 | 10,750 | 12,798 / 12,114 |
| M257 edge | 128 / 128 | 52,800 | 22,772 / 22,600 |
| N129 edge | 128 / 128 | 23,744 | 31,052 / 31,594 |
| Full with odd A pitch | 129 / 128 | 10,750 | 47,208 / 46,928 |

The odd A pitch selects scalar staging in LLVM. All aligned cases use paired DMA and exact in-range accesses. The two generated images use 690 VGPRs, 107 SGPRs and 96 KiB LDS, with 26/38 reported SGPR spills and zero private scratch. Native uses 894 VGPRs, 72 SGPRs and 224 KiB LDS. GPU timings are pending.

## Verify gfx1250 256×128 grouped FP16 output

Run the paired native/LLVM verification on gfx1250 before any performance study. All four layouts use the original 144-byte v3 packet, host alpha, FP16 C/D and 128 threads. The K/K HHS request uses the same host-alpha contract as the other three layouts. The separate K/K HSS device-alpha comparison above uses different argument handling.

The verification command checks both packed and external argument records, exact FP16 output bytes, D padding, allocation guards and record integrity. It checks a two-workgroup full problem, a clipped spatial edge with a K129 tail, an odd-A-pitch fallback and mixed scale/bias/activation with a null-input alpha-zero record. It checks all four exact writer images and eight LLVM images before launching and publishes the complete receipt only after all 128 checks succeed.

| Layout | Source row-0 UID | Clipped fixture |
|---|---|---|
| K/N | `0uU7R8qF2vcH` | M256×N129×K129 |
| M/K | `0uU7R8YD1yui` | M257×N128×K129 |
| M/N | `0uU7R8GbxpjA` | M257×N129×K129 |
| K/K | `0uU7R9Ctvxac` | M257×N129×K129 |

Build `generator-llvm-ordinary` with pinned ROCm 7.2.4 LLVM 22, optimizer level 2 and scalar software staging in two build directories, using `TL_ENABLE_LLVM_LTO=OFF` and `ON`. Enable all four options below in both builds. Set `TL_LLVM_GFX1250_K1_TENSOR_DMA=off` and `TL_LLVM_GFX1250_K1_COOPERATIVE_A=OFF`. The command below assumes you saved the next section's reference capture block as `capture-reference.sh`, set its `WRITER_TREE` and optional `WRITER_PYTHON`, and ran from the TensileLite codegen directory.

- `TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA=ON`
- `TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL=ON`
- `TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA=ON`
- `TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA=ON`

```sh
set -euo pipefail
: "${BUILD_OFF:?Set BUILD_OFF to the LTO-off build directory}"
: "${BUILD_ON:?Set BUILD_ON to the LTO-on build directory}"
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
images=$(mktemp -d)
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
for layout in kn mk mn kk; do
    WRITER_LAYOUT="$layout-row0" WRITER_PRECISION=hhs REFERENCE_DIR="$images/$layout" bash capture-reference.sh
    for mode in off on; do
        build=$BUILD_OFF
        if [[ $mode == on ]]; then build=$BUILD_ON; fi
        dir="$images/$layout/$mode"
        mkdir -p "$dir"
        "$build/generator-llvm-ordinary" --emit-config "k1-gfx1250-gridbased-$layout-256x128-hhs" \
            --target gfx1250 --output "$dir/llvm.s"
        "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$dir/llvm.s" -o "$dir/llvm.o"
        "$llvm/ld.lld" -shared --no-undefined "$dir/llvm.o" -o "$dir/llvm.hsaco"
    done
done
"${CXX:-/usr/bin/clang++-20}" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
    -isystem "$rocm/include" bench/k1-bench.cpp -L"$rocm/lib" -L"$rocm/lib64" \
    -lhipblaslt -lamdhip64 -o "$images/k1-bench"
HIP_VISIBLE_DEVICES="${HIP_DEVICE:-0}" python3 -B bench/verify-gfx1250-hhs-row0.py \
    --bench "$images/k1-bench" --llvm-readobj "$llvm/llvm-readobj" --images "$images" \
    > "$images/verification.tsv"
tail -n 1 "$images/verification.tsv"
```

The final line must be `campaign_complete`. The receipt includes the device and both loaded ELF symbols for each layout and LTO combination. Successful host compilation and CPU model checks are recorded. Physical-device verification of these four HHS rows is pending.

## Prepare the pinned writer image

Use a separate writer checkout at `e5f73a02845b4d3458fb4cf7c590de2e0357948c` and its Python environment with the pinned rocisa extension. This requires the same writer dependencies and ROCm SDK used to build the other pinned reference images. Set `WRITER_TREE` and optionally `WRITER_PYTHON`, `LLVM_BIN`, `ROCM_PATH` and `REFERENCE_DIR`. The default `WRITER_LAYOUT=kn` and `WRITER_PRECISION=hss` select UID `0uU7R8r7V1mE`. Set `WRITER_LAYOUT=kk`, `mk` or `mn` for the other operand layout, `WRITER_PRECISION=hhs` for the K/N, K/K, M/K and M/N FP16 C/D comparisons, or use `WRITER_LAYOUT=kn-row0`, `kk-row0`, `mn-row0` or `mk-row0` with HSS or HHS for a 256×128 source.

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
precision=${WRITER_PRECISION:-hss}
operand_a=Alik
source_index=1
case ${WRITER_LAYOUT:-kn}/$precision in
    kn/hss) operand_b=Bjlk
        uid=0uU7R8r7V1mE
        catalog_hash=1c6b5e0a7870ba990052aad6b049beb3907083f1047c4a615ef7052ad3b02df6
        assembly_hash=a0c130e85d524564463ad448bfcfea8cdd68aca34eb5225ad258ba27ec4a2b71
        image_hash=eafdb804d742e278f67f9c91801b2646e1e5ed2d345c74f6b0807c971c4a80cc ;;
    kn-row0/hss) operand_b=Bjlk
        source_index=0
        uid=0uU7R8r7B0ii
        catalog_hash=1c6b5e0a7870ba990052aad6b049beb3907083f1047c4a615ef7052ad3b02df6
        assembly_hash=e51f23a25b540a2d88ceca8a9968734a231be24243449e508183ed68baddc373
        image_hash=96786ff11f8e53ffa62d3a9c2e0240836aa16c20c5214ad2a611c883b4e8d5dc ;;
    kk/hss) operand_b=Bljk
        uid=0uU7R9DgDFAo
        catalog_hash=b3f5b97c254791545178540b5870465a592f7fbdd5541fb1dc84b1209853c24a
        assembly_hash=371ddc26d4ab4ff3b101cee4f5f60a1180d848f89f49425da14ae46ea9dc2a28
        image_hash=04d008dbaa2a95d5c8b2dc6cfcf0118e20ceeb36224769221202763d9ddc99bf ;;
    mn-row0/hss) operand_a=Ailk; operand_b=Bjlk
        source_index=0
        uid=0uU7R8HRCwDc
        catalog_hash=1b25165b26479a376cd2414f6d0b7b6c5b79211d7253e7d0cb2fd5b5bdeaad0e
        assembly_hash=c7559a67377b57ddfecc04e32b6331ff7822c4a2988b63e18e2eee776cf720ce
        image_hash=5047e911942aad28fba81a3f06192153eac94edbbaeb378d7d15ff1791ac46b4 ;;
    kk-row0/hss) operand_b=Bljk
        source_index=0
        uid=0uU7R9DfmUHf
        catalog_hash=b3f5b97c254791545178540b5870465a592f7fbdd5541fb1dc84b1209853c24a
        assembly_hash=bc7db1e59ca53a42a9390d32f9b56c7f3535634fbd97294fb8f34c4bea816583
        image_hash=516147aefe0816f1c24a435b5e77d9ae53eac3ff68152522440c680d2daf57f4 ;;
    mk-row0/hss) operand_a=Ailk; operand_b=Bljk
        source_index=0
        uid=0uU7R8YyEzKH
        catalog_hash=2a03785edf090dc8abe85e36f9f64095700d019ed274c9293b71b694a938d17e
        assembly_hash=d78fbbca1512f5c3a2fba4d6f3277b20aa233e9ac2748515cfaa0f0961b9ebb4
        image_hash=6bb7e300c13496d8372a824ba9600baf7b1cb36f06225599522eb3c33723db20 ;;
    kn/hhs) operand_b=Bjlk
        uid=0uU7R8qEiOva
        catalog_hash=f611f8e04c9b688afecdd6bb8334b65ad660cebfc1e8674338f417a199bbba29
        assembly_hash=511eef64502b0ea847345509fc88c41383566eac3945eb134604d9eb5cfebd5b
        image_hash=ec803130260771aca13e6465b8b1dd4f8774e7165b6e4c0b38b606ce9f1ce926 ;;
    kk/hhs) operand_b=Bljk
        uid=0uU7R9Ct4IdU
        catalog_hash=f6835e36cede82bd1fea58215455d2854c340716dd82837e09d15df625c5a5d3
        assembly_hash=4095f6ee229022c616ed2ed37948defcef06c7e899f5e1d51c50e5e54ff3eb37
        image_hash=6a2dee3c7263f8f139caf7c5fe85c4f16e9437a98b598b4c1ce4ca587c0702d1 ;;
    mk/hss) operand_a=Ailk; operand_b=Bljk
        uid=0uU7R8YxvjlF
        catalog_hash=2a03785edf090dc8abe85e36f9f64095700d019ed274c9293b71b694a938d17e
        assembly_hash=e07c93318ea6b29eca4c4d4e8966d8d013487a516a24a637aebb9e780aa32a5c
        image_hash=6a48c00079e3b4dd798bc4e4f04f4c3d87b04d5dbc7ffaae27a521899cc544c9 ;;
    mn/hss) operand_a=Ailk; operand_b=Bjlk
        uid=0uU7R8HRxB9P
        catalog_hash=1b25165b26479a376cd2414f6d0b7b6c5b79211d7253e7d0cb2fd5b5bdeaad0e
        assembly_hash=38cbda45308a8a1fcab66bfa5dd4a2fe6870fb50fe80952447bc92ceaf57e6a3
        image_hash=c9204d65b190e0b0e419fc3e6bfcec47d4a132020f3d28ad030490c609fe6e41 ;;
    mk/hhs) operand_a=Ailk; operand_b=Bljk
        uid=0uU7R8YCvQG3
        catalog_hash=8fba42b755e6ca3fc2c26fe23cbf85b6b911ac6af19656c9583ee1267415a00c
        assembly_hash=38d8cfc42878fee9d73294d72dd3c13a149d5d1163ab124a88e96ba7466af4ee
        image_hash=888493566454f19831bf79a8220ecec0d7fb46e744eb840f03af4b474f9c6343 ;;
    mn/hhs) operand_a=Ailk; operand_b=Bjlk
        uid=0uU7R8GcewIA
        catalog_hash=0b724eb30774d6eb14f629bff1f30e9aee17c5ff84745e15c6fb786523955fe0
        assembly_hash=31660862916f21e885883502dca2fe800dff510ff410442e9349bc20d5ec4dfb
        image_hash=d2c41242f6ab5b7cfd08c529bcb879d6c4fe9314254b5c57fe9e5e8caab50aa3 ;;
    kn-row0/hhs) operand_a=Alik; operand_b=Bjlk
        source_index=0
        uid=0uU7R8qF2vcH
        catalog_hash=f611f8e04c9b688afecdd6bb8334b65ad660cebfc1e8674338f417a199bbba29
        assembly_hash=e8e71a0f05dd159b2f794a3b0c59c0c98e11bd84ea636331588e1cfa0ddf73b0
        image_hash=6b5c43eefc7ec2c099302c29fe178ab0c94eedf66f314a3a5a9d744554d68f5e ;;
    mk-row0/hhs) operand_a=Ailk; operand_b=Bljk
        source_index=0
        uid=0uU7R8YD1yui
        catalog_hash=8fba42b755e6ca3fc2c26fe23cbf85b6b911ac6af19656c9583ee1267415a00c
        assembly_hash=0adb2b4739dafa657aa109e1accccbf4d4cd9bc4b8bfa6cf8860e4cf837b924f
        image_hash=4518760d6c79d6e2a47d5ab7f6fef737a6ed4f32595aa2109c8472427e4686e7 ;;
    mn-row0/hhs) operand_a=Ailk; operand_b=Bjlk
        source_index=0
        uid=0uU7R8GbxpjA
        catalog_hash=0b724eb30774d6eb14f629bff1f30e9aee17c5ff84745e15c6fb786523955fe0
        assembly_hash=61b7c330d3ccd6f4ac712872056538c81e0a07b010f855183fc334228f8a4704
        image_hash=f804d7b8eb2735b74fa8f6d6ea077fe6fd6b6006763f2820688ed90737a7b5cb ;;
    kk-row0/hhs) operand_a=Alik; operand_b=Bljk
        source_index=0
        uid=0uU7R9Ctvxac
        catalog_hash=f6835e36cede82bd1fea58215455d2854c340716dd82837e09d15df625c5a5d3
        assembly_hash=fc9717e1a5b7c84db774df57d366ce6e588f89f93672e109e07c7cf13827b37d
        image_hash=5ef3af859a0781f7cc71fdd7d7b2c3a8f130cbbd046fa032bb6656938c263661 ;;
    *) printf 'Use WRITER_LAYOUT=kn|kk|mk|mn with WRITER_PRECISION=hss|hhs, or kn-row0|kk-row0|mn-row0|mk-row0 with hss|hhs\n' >&2; exit 1 ;;
esac
catalog="$WRITER_TREE/projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/gfx1250/gfx1250/GridBased/gfx1250_Cijk_${operand_a}_${operand_b}_${precision^^}_BH_Bias_GG_HA_S_SAV_UserArgs.yaml"
printf '%s  %s\n' "$catalog_hash" "$catalog" | sha256sum --check
printf '692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c  %s\n' "$writer/tensilelite/KernelWriterAssembly.py" | sha256sum --check
export PYTHONPATH="$writer:$writer/tensilelite/Tests:$writer/tensilelite/Tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}"
export PATH="$rocm/bin:$llvm:$PATH" ROCM_PATH="$rocm" PYTHONHASHSEED=0
"$python" -B - "$catalog" "$work" "$uid" "$source_index" "$precision" <<'PY'
from pathlib import Path
import re
import sys
from tensilelite.Common import Architectures

Architectures.SUPPORTED_ISA = [(12, 5, 0)]
import codegen_harness as harness
from tensilelite.Common.Types import DebugConfig
from tensilelite.create_library.run import generateKernelObjectsFromSolutions
from tensilelite.KernelWriterAssembly import KernelWriterAssembly

catalog, work = map(Path, sys.argv[1:3])
source_index = int(sys.argv[4])
with harness._isolated_globals():
    solution, = (item for item in harness._solutions_from_logic_unguarded(catalog)
                 if item['SolutionIndex'] == source_index)
    kernel, = generateKernelObjectsFromSolutions([solution])
    assert kernel['SolutionUID'] == sys.argv[3]
    printer = KernelWriterAssembly(harness.get_assembler(), DebugConfig())
    _, assembly, error = harness.emit_one_kernel(printer, kernel, canonical=False)
    assert assembly and not error
(work / 'original.s').write_text(assembly)
if source_index == 0:
    window = r'v\[(?:260|261)-256\]'
    pattern = rf'^(v_cvt_f32_f16 +{window}, +{window})\.l(?=\s)'
    expected = 4
else:
    pattern = r'^(v_cvt_f32_f16 +v\d+, +v\d+)\.l(?=\s)'
    expected = 2
normalized, count = re.subn(pattern, r'\1', assembly, flags=re.M)
assert count == expected
if source_index == 0 and sys.argv[5] == 'hhs':
    pattern = r'^(v_cvt_f16_f32 +v\[[0-9]+-256\])\.l(?=, v\[260-256\]\s+// convert C to fp16$)'
    expected = 512
else:
    pattern = r'^(v_cvt_f16_f32 +v\d+)\.l(?=,\s)'
    expected = 16 if sys.argv[5] == 'hhs' else 0
normalized, count = re.subn(pattern, r'\1', normalized, flags=re.M)
assert count == expected
(work / 'normalized.s').write_text(normalized)
PY
assembly_file=original.s
case ${WRITER_LAYOUT:-kn}/$precision in
    mk/*|mn/*|*/hhs) assembly_file=normalized.s ;;
esac
printf '%s  %s\n' "$assembly_hash" "$work/$assembly_file" | sha256sum --check
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$work/normalized.s" -o "$work/original.o"
"$llvm/ld.lld" -shared --no-undefined "$work/original.o" -o "$work/original.hsaco"
printf '%s  %s\n' "$image_hash" "$work/original.hsaco" | sha256sum --check
```
