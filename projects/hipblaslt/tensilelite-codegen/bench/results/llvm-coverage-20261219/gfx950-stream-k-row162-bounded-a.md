# gfx950 row 162 bounded A addresses

**The opt-in profile reduced dense CPU-emulated wave instructions by 1.24% with device LTO off and 1.55% with it on.** It preserves the same launch packet, output, workspace and guard checks. GPU performance is unmeasured.

| Dense M2560 × N1024 × K4096, 256 workgroups | LTO off | LTO on |
| --- | ---: | ---: |
| Original writer | 17,494,928 | 17,494,928 |
| Rotated PGR2 | 20,763,872 | 21,455,440 |
| Rotated PGR2 with bounded A offsets | 20,505,800 | 21,122,068 |
| Extra LLVM instructions over the writer after the change | 17.2% | 20.7% |

The rotated control forms full 64-bit A pointers for five groups of eight FP16 values. On the LTO-off build, ten load sites over the two phases issue 573,440 `v_lshl_add_u64` operations. Five backedge updates issue another 286,720. The shared LLVM LDS builder applies the same range proof it already uses for B. When both complete matrices fit unsigned 32-bit byte offsets and the existing alignment and full-panel checks pass, LLVM forms each A pointer from a uniform batch base and a lane's byte offset. It emits its existing scalar staging path for failing inputs.

The three arms issue the same 786,432 128-bit global loads and 1,310,720 MFMA instructions. Adding the guard removes 991,232/1,032,192 64-bit shift-add and 696,320 64-bit multiply-add issues, while adding 1,417,216 simple vector adds in each LLVM build. Wait issues increase by 65,536 with LTO off and decrease by 57,344 with it on. Both candidates still allocate 30,212 LDS bytes and zero bytes of private scratch. The bounds-checked CPU replays cover the dense case, the order-sensitive fold, tails, independently misaligned operands and active epilogue. Both LTO settings preserve all 41 fields of the original 216-byte launch packet and reproduce their assembly, object and linked code object byte for byte.

## Build and compare on a gfx950

Run the blocks from the repository root in one Bash session. Use ROCm 7.2.4 and a host Clang 20 compiler. Set `ROW162_ORIGINAL` to the pinned writer code object, or set `WRITER_ROOT` and `WRITER_PYTHON` to rebuild it with the [pinned writer and catalog](gfx950-stream-k-four-parts.md#pinned-host-and-writer).

```bash
set -euo pipefail
component="$(git rev-parse --show-toplevel)/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx950-row162-bounded-a.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}

git rev-parse HEAD > "$out/revision.txt"
"$host_cxx" --version > "$out/host-clang.txt"
"$llvm/clang++" --version > "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"

original="$out/original.hsaco"
if [[ -n ${ROW162_ORIGINAL:-} ]]; then
  cp "$ROW162_ORIGINAL" "$original"
else
  python3 -B "$component/bench/prepare-gfx950-stream-k-row162.py" \
    --writer-root "${WRITER_ROOT:?set the pinned writer checkout}" \
    --writer-python "${WRITER_PYTHON:?set the pinned writer Python}" \
    --rocm-root "$sdk" --output "$original"
fi
printf '%s  %s\n' 9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae "$original" |
  sha256sum --check
original_symbol=$("$llvm/llvm-readobj" --notes "$original" |
  awk '/^    \.name:/ && !n++ {print $2}')
test -n "$original_symbol"

link=()
for name in amdhip64 hipblaslt; do
  libdir="$runtime/lib"
  [[ -f "$libdir/lib$name.so" ]] || libdir="$runtime/lib64"
  test -f "$libdir/lib$name.so"
  link+=("-L$libdir" "-Wl,-rpath,$libdir")
done
"$host_cxx" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k0-bench.cpp" "${link[@]}" \
  -lhipblaslt -lamdhip64 -o "$out/k0-bench"

profile=k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate
for lto in OFF ON; do
  build="$out/build-$lto"
  mkdir -p "$out/$lto"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for arm in rotate rotate-bounded-a; do
    configuration=$profile
    [[ "$arm" != rotate-bounded-a ]] || configuration=$profile-bounded-a
    base="$out/$lto/$arm"
    for run in first repeat; do
      "$build/generator-llvm-ordinary" --emit-config "$configuration" \
        --target gfx950 --output "$base-$run.s"
      "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
        "$base-$run.s" -o "$base-$run.o"
      "$llvm/ld.lld" -shared --no-undefined "$base-$run.o" -o "$base-$run.hsaco"
    done
    for ext in s o hsaco; do cmp "$base-first.$ext" "$base-repeat.$ext"; done
  done
  sha256sum "$original" "$out/$lto/"*-first.hsaco > "$out/$lto/images.sha256"
done
printf 'Build and device receipts go in %s\n' "$out"
```

Run correctness for both builds before starting any timings. The runner checks each image's D, FP32 workspace, queue state and guards on the batched edge and dense inputs. Its timing mode repeats those checks, runs each arm once per round in a balanced six-round cycle, then rechecks the dense outputs before releasing any samples. It reports microseconds per kernel launch.

```bash
for lto in OFF ON; do
  images=("$original" "$original_symbol" "$out/$lto/rotate-first.hsaco"
          "$out/$lto/rotate-bounded-a-first.hsaco")
  "$out/k0-bench" --stream-k-row162-bounded-a verify "${images[@]}" |
    tee "$out/$lto/verify.log"
done
for lto in OFF ON; do
  images=("$original" "$original_symbol" "$out/$lto/rotate-first.hsaco"
          "$out/$lto/rotate-bounded-a-first.hsaco")
  "$out/k0-bench" --stream-k-row162-bounded-a time "${images[@]}" 12 120 |
    tee "$out/$lto/timing.partial.tsv"
  mv "$out/$lto/timing.partial.tsv" "$out/$lto/timing.tsv"
done
```

Compare `rotate-bounded-a` with `rotate` within each round of `row162_bounded_a_sample`. Use the native writer arm as the production baseline. Keep separate ratios for the two LTO modes.
