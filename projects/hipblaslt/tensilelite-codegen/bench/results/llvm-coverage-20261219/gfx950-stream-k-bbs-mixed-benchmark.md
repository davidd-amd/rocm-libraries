# Compare the gfx950 32×32 mixed BBS Stream-K kernel

These mixed benchmark packets split five trailing output tiles into four
parts and compute the preceding tiles whole. CPU replay matched the pinned writer
in both device LTO builds. The LLVM objects record ten scalar spills in
each build. Device time remains unmeasured.

Use `k0-32x32-sk5-mixed-split4-depth128-bbs-kn` for a mixed queue packet and
`k0-32x32-sk5-split4-depth128-bbs-kn` when every output tile has four parts.
Both use BF16 A/B/C/D with A contiguous in K, B contiguous in N, and FP32
accumulation and workspace. Each matches the native 216-byte v3 launch
packet with 41 entries, a 64-lane wave and 256 threads per workgroup.
Each named entry rejects the other launch policy. BBS row181 remains
gated in the catalog selector.

| Mixed case | Whole / split tiles | Six words at byte 72 | D / valid FP32 workspace values checked |
|---|---:|---|---:|
| M65 N35 K513, batch 2 | 7 / 5 | `5, 27, 0x40000005, 4, 1, 9` | 4,550 / 5,004 |
| M193 N35 K512, batch 1 | 9 / 5 | `4, 29, 0x40000005, 4, 1, 11` | 6,755 / 1,548 |

The fixtures also check D padding, workspace and flag guards, and restored
queue and arrival counters. The 20 FP32 planes belong to the split suffix.
Whole tiles write D directly. CPU checks also cover positive-zero beta with
null C and no writes for malformed packets.

| Mixed code object | LDS bytes | SGPRs | VGPRs | Scalar spills | Private bytes |
|---|---:|---:|---:|---:|---:|
| Pinned writer | 17,920 | 86 | 73 | 0 | 0 |
| LLVM, device LTO off | 4,484 | 106 | 80 | 10 | 0 |
| LLVM, device LTO on | 4,484 | 106 | 84 | 10 | 0 |

## Build with the pinned toolchain

Run the blocks in one Bash shell from the ROCm Libraries checkout.
The tested host compiler is Clang 20.1.2. Use the ROCm 7.2.4 SDK's AMD
LLVM 22.0.0git at revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`
and a compatible HIP/hipBLASLt runtime.

```bash
set -euo pipefail
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-"$sdk"}
host_cxx=${CXX:-/usr/bin/clang++-20}
llvm="$sdk/lib/llvm/bin"
out=$(mktemp -d /tmp/gfx950-mixed-bbs.XXXXXX)
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F f58b06dce1f9c15707c5f808fd002e18c2accf7e "$out/device-clang.txt"
"$host_cxx" --version | tee "$out/host-compiler.txt"
git -C "$repo" rev-parse HEAD > "$out/revision.txt"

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

for lto in OFF ON; do
  build="$out/build-$lto"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm/llvm-config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_LLVM_MC="$llvm/llvm-mc" \
    -DTL_LLVM_READOBJ="$llvm/llvm-readobj" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
done
```

## Prepare the original and verify before timing

The reference is solution 181, UID `0uR2gHomdzRs`, in
`Origami/gfx950_Cijk_Alik_Bjlk_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml` at writer
commit `507324fffa540b53e9e2d4da45ddce57742c5417`. The helper verifies the
catalog, writer, assembly, object, linked image and symbol. Its BBS catalog
SHA-256 is `8dfb2f839ca35762e7a26c0df4827dbcdcc42959050288c5525df3137e2c783e`.

```bash
pin=507324fffa540b53e9e2d4da45ddce57742c5417
writer="$out/writer"
git -C "$repo" worktree add --detach "$writer" "$pin"
test "$(git -C "$writer" rev-parse HEAD)" = "$pin"
package="$writer/projects/hipblaslt/tensilelite"
(cd "$package" && ROCM_PATH="$sdk" uv sync)
original="$out/original-181-bbs.hsaco"
python3 -B "$component/bench/prepare-gfx950-stream-k-row162.py" --row 181 \
  --writer-root "$writer" --writer-python "$package/.venv/bin/python" \
  --rocm-root "$sdk" --output "$original" | tee "$out/writer-181.txt"

writer_symbol=$(tail -n 1 "$out/writer-181.txt")
symbol=tensilelite_stream_k5_mixed_split4_depth128_32x32_bbs
for lto in OFF ON; do
  base="$out/row181-mixed-$lto"
  generator="$out/build-$lto/generator-llvm-ordinary"
  "$generator" --emit-config k0-32x32-sk5-mixed-split4-depth128-bbs-kn \
    --target gfx950 --output "$base.s"
  "$generator" --emit-config k0-32x32-sk5-mixed-split4-depth128-bbs-kn \
    --target gfx950 --output "$base-repeat.s"
  cmp "$base.s" "$base-repeat.s"
  "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
  "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  pair=(181-mixed-bbs-kn "$original" "$writer_symbol" "$base.hsaco" "$symbol")
  "$out/k0-bench" --stream-k-catalog verify "${pair[@]}"
  "$out/k0-bench" --stream-k-catalog time "${pair[@]}" 8 40 | tee "$base-timings.tsv"
done
```

The timed command checks both cases, times the first case with alternating
arm order, and checks it again before releasing any samples. The CPU
replay exercised the same inputs. The strict HIP build and a host mock
checked timing order and sample suppression on pre- and post-timing
failures. The pinned reference image SHA-256 is
`bdf06f968b96c22d2b8982b9c9522e611a2518323031beaf12094ed05609033d`.

## Compare K/K, M/K and M/N

The other three operand layouts use the same mixed packets, workspace
mapping and correctness gates. The runner checks the declared static LDS
on both loaded functions before any kernel launch. Both LTO candidates
use 4,484 bytes.

| Layout | Benchmark key | Pinned original LDS |
|---|---|---:|
| K/K | `193-mixed-bbs-kk` | 84,480 B |
| M/K | `181-mixed-bbs-mk` | 84,480 B |
| M/N | `162-mixed-bbs-mn` | 67,584 B |

The pinned writer uses its original PGR3 or PGR4 schedule. The named
LLVM candidates use PGR2. The ELF metadata and descriptors agree on the
LDS numbers above. The two shared fixtures checked 11,305 D values and
6,552 valid FP32 workspace values per image across both LTO builds,
including the padding, queue state and guards. Device timing is pending.
[Source rows and CPU results](gfx950-stream-k-bbs-operand-layouts.md)

After building the runner and both generators and preparing the pinned
writer checkout above, run this block in the same shell. The layout
option selects the exact catalog file and row, including where two source
files share a solution index.

```bash
for selection in 'kk 193' 'mk 181' 'mn 162'; do
  read -r layout row <<< "$selection"
  original="$out/original-bbs-$layout.hsaco"
  python3 -B "$component/bench/prepare-gfx950-stream-k-row162.py" --bbs-layout "$layout" \
    --writer-root "$writer" --writer-python "$package/.venv/bin/python" \
    --rocm-root "$sdk" --output "$original" | tee "$out/writer-bbs-$layout.txt"
  writer_symbol=$(tail -n 1 "$out/writer-bbs-$layout.txt")
  for lto in OFF ON; do
    generator="$out/build-$lto/generator-llvm-ordinary"
    configuration="k0-32x32-sk5-mixed-split4-depth128-bbs-$layout"
    base="$out/row$row-mixed-bbs-$layout-$lto"
    "$generator" --emit-config "$configuration" --target gfx950 --output "$base.s"
    "$generator" --emit-config "$configuration" --target gfx950 --output "$base-repeat.s"
    cmp "$base.s" "$base-repeat.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
    symbol=$("$llvm/llvm-readobj" --notes "$base.hsaco" |
      awk '/^    \.name:/ && !n++ {print $2}')
    pair=("$row-mixed-bbs-$layout" "$original" "$writer_symbol" "$base.hsaco" "$symbol")
    "$out/k0-bench" --stream-k-catalog verify "${pair[@]}"
    "$out/k0-bench" --stream-k-catalog time "${pair[@]}" 8 40 | tee "$base-timings.tsv"
  done
done
```

The strict HIP build and mock exercised the same runner for all four
layouts. An LDS mismatch on either arm stopped the run before launch.
A failed correctness check before or after timing suppressed every
sample.
