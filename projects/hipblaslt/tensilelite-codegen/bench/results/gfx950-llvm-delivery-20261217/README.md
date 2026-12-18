# Standalone gfx950 LLVM generator delivery

The standalone LLVM generator uses 67.6% less C++ library code and 70.4% less total generator code than the pinned handwritten generator. K0, grouped K1 and the 16×16 control pass the gfx950 assembly, launch ABI and repeatability checks. The median time to produce a linked code object is 4.3× the handwritten path for K0 and 3.7× for K1. These are CPU generation times. GPU throughput was outside this check.

| Generator | C++ library lines | All generator lines | Clean build vs handwritten | Incremental CLI rebuild vs handwritten |
| --- | ---: | ---: | ---: | ---: |
| Handwritten C++ | 7,455 | 9,820 | +0.0% | +0.0% |
| LLVM split-count hybrid | 7,713 | 10,082 | +31.5% | +141.8% |
| Whole-function LLVM | 2,418 | 2,902 | −11.2% | +110.1% |

Generation timings show relative changes in median and p95 versus the handwritten generator.

| Request | Generator | API | CLI | Assemble | Link | CLI to linked object |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| k0 | native | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% |
| k0 | hybrid | +151.9% / +148.1% | +180.2% / +173.8% | +2.8% / −5.3% | +6.0% / +4.2% | +39.7% / +32.9% |
| k0 | llvm | +3461.0% / +5726.2% | +1800.2% / +1715.7% | −54.7% / −54.7% | +5.6% / +9.3% | +330.2% / +308.0% |
| k1 | native | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% |
| k1 | hybrid | +0.0% / +4.0% | +37.4% / +27.9% | −1.3% / −1.6% | −4.9% / +0.9% | +5.0% / −0.7% |
| k1 | llvm | +2432.9% / +3986.5% | +1650.6% / +1493.2% | −63.9% / −64.5% | −1.1% / +1.6% | +268.4% / +242.6% |
| k0-16x16 | native | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% | +0.0% / +0.0% |
| k0-16x16 | hybrid | −2.4% / +1.5% | +41.5% / +60.1% | +2.2% / +5.1% | +1.6% / +7.7% | +9.7% / +24.9% |
| k0-16x16 | llvm | +2821.7% / +3936.5% | +1743.1% / +1625.4% | −55.3% / −55.0% | +2.1% / −5.0% | +319.7% / +308.2% |

[Per-file inventory](inventory.tsv)

## What LLVM replaces

| Responsibility | Handwritten path | Whole-function LLVM path |
| --- | --- | --- |
| Arguments and traversal | Register-bound assembly from the native ordinary and grouped composers | The shared argument router and traversal builder produce typed values for all three requests. LLVM selects and schedules the integer instructions. |
| Split count and operand traversal | Native split-count and offset emitters. The hybrid swaps in `lower_llvm_split_count` only for K0. | The ordinary builder computes one quotient and remainder for operand traversal and the full and tail loops. LLVM lowers the arithmetic in the kernel function. |
| Reduction and synchronization | Native LD/ST scheduling, LDS publishing and register allocation | The shared reduction builder supplies layout, dependencies, synchronization and the MFMA intrinsic. LLVM selects the memory instructions, assigns registers, schedules instructions and inserts target waits. |
| Output | Separate native assembly for the direct and workspace store paths | The shared builders express the direct epilogue and raw FP32 split partials. The existing host conversion companion consumes the workspace. |

K0, grouped K1 and the 16×16 control call the same `build_kernel`, `emit_launch`, `emit_split_plan`, `emit_lds_reduction` and `emit_launch_output` definitions. K1 supplies a 29-field launch layout, grouped-record policy, a 16×16 macro tile, its LDS padding and a prefetch default. K0 and the control share the 33-field layout. Their geometry comes from their respective app configurations. The supported MFMA shape remains 16×16×16.

The LLVM executable's build closure excludes the native `ordinary-composition.cpp`, `k1-composition.cpp`, `register-allocation.cpp` and the hybrid `llvm-split-count.cpp`. Shared launch layout and metadata code is counted once per target. The independent native executable still uses its original composers. Building both executables from the candidate checkout brings the shared source inventory to 12,140 lines, with 9,238 reachable only from native. [Coexistence inventory](coexistence.tsv) [Linked source inventory](inventory.tsv) · [Linked symbols](replacement-symbols.txt)

## What the CPU checks establish

- All three LLVM outputs assemble and link for gfx950. They repeat byte for byte across requests in the same process and across fresh processes. The geometry refactor preserves the earlier LLVM assembly bytes. The native build matches all three original captures. The prior hybrid differs from the original on K0's lowered split count and matches the other two original files. [Artifact hashes](artifacts.tsv)
- The LLVM ELF metadata matches independent captures for symbol, argument names, sizes and offsets, KernArgsVersion 3, wave64 and workgroup sizes. K0 uses 176 argument bytes and 12,672 LDS bytes, grouped K1 uses 144 argument bytes and 6,528 LDS bytes, and the ordinary control uses 176 argument bytes and 6,400 LDS bytes. The test verifies the compiler's emitted resource declarations against object metadata. [ABI receipt](abi.txt)
- The CPU replay compiles the optimized kernel IR for x86 and models workgroups and MFMA. It checks K0 ordinary and pointer-array launches, synthetic grouped routes, partial tiles, two split-K schedules and workspace writes. K1 covers packed 124-byte and external 196-byte grouped records and inline output. Both LTO profiles pass all 12 registered integration tests, including the gfx90a replays and stock wait-pass comparison. The standalone generator performs ahead-of-time compilation. The replay cannot establish GPU throughput or installed conversion-library resolution. [Device LTO on](ctest-lto-on.txt) · [Device LTO off](ctest-lto-off.txt)

## Reproduce

The native source pin is `33a1e323801afece7af18214a61adb5beaf0bfad`. The hybrid pin is `626b3f3e2a6fcfe0f7bf4b7bb642d1e455362e2a`. The whole-function candidate is `9a7fed282c3`. Each build starts at `projects/hipblaslt/tensilelite-codegen`. All used host Clang 20.1.2, Release, Unix Makefiles and `CMAKE_EXPORT_COMPILE_COMMANDS=ON`. The hybrid links LLVM 20.1.2. The whole-function build links ROCm 7.2.4 AMD LLVM 22.0.0git at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`. ROCm's `llvm-mc` and `ld.lld` were shared for the measured assembly and link stages.

Build the native and hybrid `generator` targets. Set `TL_ENABLE_LLVM_CODEGEN=ON` for the hybrid and point `TL_LLVM_INCLUDE_DIR` and `TL_LLVM_LIBRARY` to its LLVM 20.1.2 headers and libraries. Build the current `generator-llvm-ordinary` with `TL_ENABLE_LLVM_ORDINARY=ON`, `TL_ENABLE_LLVM_LDS_PILOT=ON`, `TL_ENABLE_LLVM_K0_WIDE_STAGING=ON`, and `TL_ENABLE_LLVM_LTO=ON`. CMake's `TL_LLVM_CONFIG` and `TL_LLVM_DEVICE_CLANG` select the matching ROCm SDK. Rerun CTest in another build with device LTO off. The clean build times use two pinned CPU cores. Each incremental build touches only `main.cpp` and rebuilds the same target.

Run the benchmark from this source tree. It needs Python 3 with Pygments, the Makefile build trees, their matching source directories, and one available CPU. On an AMD Ryzen AI 7 PRO 350 the measurements used CPU 0, three warmup calls, and 32 measured rounds per request and entry point. The API times include `kernel::generate` through its in-memory result. CLI times include process startup and assembly file publication. Assembly and linking start separate processes. The CLI check compares every generated source with its request's starting bytes after timing. The independent ABI and reference checks are listed above.

```sh
taskset -c 0 python3 bench/gfx950-generator-comparison.py \
  --llvm-mc "$llvm_bin/llvm-mc" --ld-lld "$llvm_bin/ld.lld" \
  --build native "$native_src" "$native_build" generator \
  --build hybrid "$hybrid_src" "$hybrid_build" generator \
  --build llvm "$llvm_src" "$llvm_build" generator-llvm-ordinary \
  --output "$results"
```

[Isolated extension trial patches, cost and CPU evidence](extension-trials/README.md)
