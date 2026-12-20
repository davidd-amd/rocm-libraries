# Time the gfx942 K1 register-rotation case at K1024

The opt-in `--gfx942-register128-rotation` command adds the proved
K1024 case to the existing grouped benchmark. It compares the pinned
native HSS row 0, regular LLVM PGR2 A+B and rotating LLVM PGR2 A+B.
The benchmark still checks and times the same K64/K65 fixtures. It
also times the two aligned asymmetric K1024 records and checks their
odd-A and odd-B variants on both launch routes. GPU results are pending.

The new timing case is `aligned-k1024-asymmetric`. It launches a
32×16×1024 record and a 16×48×1024 record as one five-workgroup
dispatch. The odd-stride variants exercise the scalar fallback and
do not produce timing samples. Use the long aligned case to test the
loop-copy change measured on the CPU. The five-workgroup launch measures
a small grouped workload. [CPU instruction evidence](gfx942-k1-register-rotation.md)

## Prepare the pinned images

Run from the ROCm Libraries checkout containing the named generator
and benchmark profiles. Set `GFX942_ROW0_ORIGINAL` to the pinned native
writer image. Use a complete ROCm 7.2.4 SDK and host Clang 20.1.2.
[Rebuild the pinned native image](gfx942-k1-register128-device.md#recreate-the-pinned-writer-image)

```bash
set -euo pipefail
component="$PWD/projects/hipblaslt/tensilelite-codegen"
runtime=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
host=${CXX:-/usr/bin/clang++-20}
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
run_dir=$(mktemp -d /tmp/gfx942-k1-row0-rotation.XXXXXX)
echo "Receipts in $run_dir"
git rev-parse HEAD > "$run_dir/revision.txt"
"$host" --version > "$run_dir/host-clang.txt"
"$llvm/clang++" --version > "$run_dir/device-clang.txt"
grep -F 'clang version 20.1.2' "$run_dir/host-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$run_dir/device-clang.txt"
cp "${GFX942_ROW0_ORIGINAL:?set GFX942_ROW0_ORIGINAL to the pinned writer image}" "$run_dir/native.hsaco"

"$host" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
  -isystem "$runtime/include" "$component/bench/k1-bench.cpp" \
  -L"$runtime/lib" -L"$runtime/lib64" -lhipblaslt -lamdhip64 -o "$run_dir/k1-bench"
for lto in off on; do
  work="$run_dir/$lto"
  build="$run_dir/build-$lto"
  mkdir -p "$work"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host" -DTL_LLVM_CONFIG="$llvm/llvm-config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_LLVM_BACKEND_OPT_LEVEL=2 \
    -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
    -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_ENABLE_LLVM_LTO="${lto^^}"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  generator="$build/generator-llvm-ordinary"
  for repeat in '' -repeat; do
    "$generator" --emit-config k1 --target gfx942 --output "$work/pgr2-ab$repeat.s" \
      --lds-copy register128
    "$generator" --emit-config k1-register128-pgr2-rotate --target gfx942 \
      --output "$work/pgr2-ab-rotate$repeat.s"
    for arm in pgr2-ab pgr2-ab-rotate; do
      image="$work/$arm$repeat"
      "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx942 -filetype=obj "$image.s" -o "$image.o"
      "$llvm/ld.lld" -shared --no-undefined "$image.o" -o "$image.hsaco"
    done
  done
  for arm in pgr2-ab pgr2-ab-rotate; do
    for ext in s o hsaco; do cmp "$work/$arm.$ext" "$work/$arm-repeat.$ext"; done
  done
done
(cd "$run_dir" && sha256sum -c - <<'HASHES'
df8f03f25991b5014abb7bcd254203c9ad143c6babc404204100f12688b7c602  native.hsaco
687db76feccadaed8c1cbd9c7bb13b7018b37e3b5b93958d47460e33cd33a1db  off/pgr2-ab.hsaco
4929d9369b1e9c24021f4044a3acaf5211732d5f621e0ab7f101e31a60765daf  off/pgr2-ab-rotate.hsaco
093829021ed2e05f677fa606444c34af4971c4437b1fc184f58d98dc7b2c0bcc  on/pgr2-ab.hsaco
5f46dc77ca51d85732155863c2e66bddecec01809012cd4e533016148a19188b  on/pgr2-ab-rotate.hsaco
HASHES
)
(cd "$run_dir" && sha256sum k1-bench native.hsaco {off,on}/pgr2-ab{,-rotate}.{s,o,hsaco} > SHA256SUMS)
```

## Verify and time on gfx942

Keep `run_dir` and `llvm` set from the previous block, or set them to
the prepared artifact directory and the pinned LLVM `bin` directory.
Set `HIP_DEVICE` to the target device ordinal. Set `VERIFY_ONLY=1`
to stop after correctness. Use a positive multiple of six for `ROUNDS`.
The default runs all six arm permutations three times and puts every
arm in every position twice per cycle for each timed case and route.

```bash
set -euo pipefail
: "${run_dir:?set run_dir to the prepared artifact directory}"
: "${llvm:?set llvm to the pinned LLVM bin directory}"
runtime=${ROCM_PATH:-/opt/rocm-7.2.4}
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
(cd "$run_dir" && sha256sum -c SHA256SUMS)
receipts=$(mktemp -d "$run_dir/rotation-k1024.XXXXXX")
echo "Device receipts in $receipts"
rounds=${ROUNDS:-18}
symbol() {
  "$llvm/llvm-readobj" --notes "$1" | awk '/^    \.name:/ && !found {print $2; found=1}'
}
run_cohort() {
  local mode=$1 lto=$2 image entry log
  shift 2
  local -a inputs=()
  for image in "$run_dir/native.hsaco" "$run_dir/$lto/pgr2-ab.hsaco" "$run_dir/$lto/pgr2-ab-rotate.hsaco"; do
    entry=$(symbol "$image")
    test -n "$entry"
    inputs+=("$image" "$entry")
  done
  log="$receipts/row0-pgr2-rotation-k1024-lto-$lto-$mode"
  {
    printf 'cohort\tgfx942-hss-row0-rotation-k1024\tprefetch\t2\tdevice_lto\t%s\n' "$lto"
    "$run_dir/k1-bench" --gfx942-register128-rotation "$mode" "${inputs[@]}" "$@"
  } | tee "$log.partial.tsv"
  grep -Fqx verification_complete "$log.partial.tsv"
  if [[ $mode == time ]]; then grep -Fqx postverification_complete "$log.partial.tsv"; fi
  awk -F '\t' -v timed="$mode" -v rounds="$rounds" '
    BEGIN {
      arms[1]="native"; arms[2]="pgr2-ab"; arms[3]="pgr2-ab-rotate"
      routes[1]="packed"; routes[2]="external"
      cases[1]="aligned-k1024-asymmetric"
      cases[2]="odd-a-k1024-asymmetric"; cases[3]="odd-b-k1024-asymmetric"
    }
    $1=="verified" || $1=="postverified" { ++verified[$1,$2,$3,$4] }
    $1=="sample" { ++samples[$2,$3,$6] }
    END {
      for (r in routes) for (a in arms) {
        for (c in cases) {
          if (verified["verified",cases[c],routes[r],arms[a]] != 1) exit 1
          if (timed=="time" && verified["postverified",cases[c],routes[r],arms[a]] != 1) exit 1
        }
        if (timed=="time" && samples[cases[1],routes[r],arms[a]] != rounds) exit 1
        if (samples[cases[2],routes[r],arms[a]] || samples[cases[3],routes[r],arms[a]]) exit 1
      }
    }
  ' "$log.partial.tsv"
  mv "$log.partial.tsv" "$log.tsv"
}

for lto in off on; do run_cohort verify "$lto"; done
if [[ ${VERIFY_ONLY:-0} != 1 ]]; then
  for lto in off on; do
    run_cohort time "$lto" "${WARMUPS:-6}" "$rounds" "${LAUNCHES_PER_SAMPLE:-20}"
  done
fi
```

Both LTO builds pass correctness before the first timed launch. The
benchmark repeats all checks immediately before and after each timing
run. For every image, it compares D bytes and allocation guards to the
CPU oracle and confirms the input arguments stayed intact. The shell
publishes a completed receipt only after both verification markers and
the requested K1024 samples for every arm and route. A failed attempt
stays in a `.partial.tsv` file. The previous command and receipt names
are unchanged.

Compare `pgr2-ab` and `pgr2-ab-rotate` on `aligned-k1024-asymmetric`
within the same LTO setting and launch route. Use `native` as a separate
reference. Read the K64/K65 results separately.

## Local verification

A strict HIP host build and the grouped fixture tests passed. All five
linked images passed the same 28 CPU cases and routes. Each matched
340,416 D values and preserved 85,042 padding slots. The previous 22
case and route receipts still compare byte for byte. A mock verified
the balanced order and failure gates, including an external-route
postcheck failure and a missing aligned K1024 sample. Neither failure
produced a completed time receipt. No physical GPU timing was run.
