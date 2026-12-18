# gfx950 K0 and K1 host code generation

**BOLT reduced CPU generation time by 9.3–13.5% across the gfx950 prefetch matrix.** The complete pipeline remains roughly 3.3–3.8× slower than the handwritten generator on the same requests. The earlier LLVM delivery reduced the size of the C++ library and established implementation coverage. That comparison used stock LLVM with BOLT disabled. The earlier gfx90a BOLT profile already transfers most of the speedup to gfx950. The new opt-in CMake target trains on gfx950 and verifies its outputs directly.

## Why it takes longer

The handwritten generator already knows which instructions and registers to emit. LLVM spends most of the extra time optimizing IR and running the AMDGPU backend. Instruction selection is the largest named backend pass in these requests. InstCombine accounted for a sizable share in the LTO-on run. Register coalescing, scheduling, liveness, and wait insertion each account for a smaller part of the rest. Writing the ABI metadata took a small share of generation time. The narrowly targeted gfx90a wait optimizations therefore cannot remove most of this cost.

The phase measurements use medians from 16 in-process generation calls per request. LLVM pass timers and instruction-pointer samples were collected in separate runs. The per-module pass timings in the LTO-off report cover the legacy backend. The phase timer separately measures its IR optimizer.  · [CPU samples](ip-samples.tsv)

## What changed and what it saved

The new `gfx950-host-bolt` target uses the existing post-link host optimizer. BOLT places hot x86 blocks and functions closer together and splits cold code out of line. The GPU compiler still runs the same optimization and code-generation pipeline. gfx950 uses stock LLVM wait insertion. Training uses gfx950 K0 and K1 in the device-LTO-off executable and applies that profile to both builds. Full BOLT instrumentation of the device-LTO-on executable crashed with BOLT 19.1.1, as it did in the earlier gfx90a work.

These are medians over 32 randomized rounds on one CPU. CPU generation includes the CLI and assembly-file publication. The complete pipeline also assembles and links with the same ROCm tools for every variant. The paired CPU results favored BOLT over stock. The CMake prefetch matrix recorded 9.3–13.5% savings across all eight cases. In a separate profile-transfer run, compared with the previously trained gfx90a BOLT binary on these same inputs, the median CPU differences were small in all four cases. The previous work already captures most of the host layout gain.

Lowering the backend from O2 to O1 changed every kernel's assembly. Both BOLT function orderings preserved bytes. CDSort showed a mixed result against the existing HFSORT recipe, so the target uses HFSORT.  · [O1 byte differences](backend-o1.tsv)

In a separate 16-pair check, reusing the earlier gfx90a-built live-interval overlay with BOLT further reduced CPU generation time on gfx950. It matched the stock assembly in both modes. The comparison includes the overlay and the existing host layout together. The matcher and post-legalization probes showed mixed effects, so the gfx950 target keeps the pinned SDK passes.

## Correctness and replay

The two device LTO builds have separate stock references. Each BOLT executable must match its corresponding stock output byte for byte through assembly, ELF, and HSACO, with a fresh repeat. The workflow covers K0 prefetch 0, 1 and 2 and grouped K1. It checks the gfx950 launch ABI against the original captures and also checks the 16×16 control. These measurements describe CPU code generation. GPU execution speed is outside this comparison. The 12 LLVM CTests also passed in each mode. [ABI and parity](bolt-abi-and-parity.txt)  · [Warm cache replay](bolt-cache.txt) · [Timed artifact hashes](pipeline-parity.tsv) · [CTest with LTO on](ctest-lto-on.txt) · [CTest with LTO off](ctest-lto-off.txt)

Use host Clang 20.1.2, ROCm 7.2.4 with AMD LLVM build 26084 at `f58b06dce1f9c15707c5f808fd002e18c2accf7e`, and BOLT 19.1.1. The handwritten reference is `33a1e323801afece7af18214a61adb5beaf0bfad`. The LLVM source baseline is `66a491d8512`. Use the existing [two-build configuration](../../README.md#bolt-profiling-of-the-native-wait-pass-test-executable) with wide K0 staging and both LTO settings. Pin the workflow to one otherwise idle logical CPU for timing.

```sh
taskset -c "$cpu" cmake --build "$build_on" --target gfx950-host-bolt
```

The target prints the output directory with the optimized host binaries and raw timing pairs. Use [measure.py](measure.py) with `--llvm-bin` and an entry for each native, stock, and BOLT executable to repeat the complete pipeline comparison.

```sh
taskset -c "$cpu" python3 measure.py --llvm-bin "$llvm_bin" --output "$results" \
  --program native "$native_generator" native \
  --program stock-on "$build_on/generator-llvm-ordinary" stock-on \
  --program stock-off "$build_off/generator-llvm-ordinary" stock-off \
  --program bolt-on "$bolt_run/lto-on/generator-bolt" stock-on \
  --program bolt-off "$bolt_run/lto-off/generator-bolt" stock-off
```
