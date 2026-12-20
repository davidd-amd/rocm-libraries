# Run the gfx942 grouped K1 rotation comparison

The three arms are pinned native row 0, LLVM A+B with PGR2, and LLVM
A+B with PGR2 plus register rotation. The existing benchmark handles
the same launch packets, data, correctness checks and timing order for
all three. The commands below label the receipts explicitly. GPU
correctness and timing still require the gfx942 device.

## Build the two LTO sets

Run from the ROCm Libraries checkout containing the named
`k1-register128-pgr2-rotate` profile. Use a complete ROCm 7.2.4 SDK at
`ROCM_PATH` with the pinned AMD LLVM development libraries, and
`CXX` set to host Clang 20.1.2. Set `GFX942_ROW0_ORIGINAL` to the native
HSACO. The existing writer recipe can reproduce it from the pinned
catalog and writer. [Pinned writer instructions](gfx942-k1-register128-device.md#recreate-the-pinned-writer-image)

Paste this block into Bash. It builds the existing HIP host and two
LLVM generators, regenerates each assembly/object/image twice, and
checks the exact linked artifacts. It does not open a GPU.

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

Use the same shell or set `run_dir` to the directory printed above and
`llvm` to the pinned SDK's `lib/llvm/bin`. Set `HIP_DEVICE` to the
visible device ordinal. Set `VERIFY_ONLY=1` for correctness alone.

The script stops before timed launches until both LTO builds pass
all three images on both packed and external launches. The benchmark
then rechecks the same inputs immediately before and after timing.
Those checks compare every output byte and allocation guard with the
CPU oracle and confirm that the input argument records stayed intact.
The 18 default measured rounds repeat all six arm permutations three
times. Override `ROUNDS` with a positive multiple of six. Every timed
case rotates the three arms equally through all three positions.

```bash
set -euo pipefail
: "${run_dir:?set run_dir to the prepared receipt directory}"
: "${llvm:?set llvm to the pinned LLVM bin directory}"
runtime=${ROCM_PATH:-/opt/rocm-7.2.4}
export LD_LIBRARY_PATH="$runtime/lib:$runtime/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
(cd "$run_dir" && sha256sum -c SHA256SUMS)
receipts=$(mktemp -d "$run_dir/receipts.XXXXXX")
echo "Device receipts in $receipts"
cat > "$receipts/arm-map.tsv" <<'COHORT'
runner_slot	arm	profile
original	native	pinned-gfx942-hss-row0
scalar	pgr2-ab	k1-register128
wide	pgr2-ab-rotate	k1-register128-pgr2-rotate
COHORT
symbol() {
  "$llvm/llvm-readobj" --notes "$1" | awk '/^    \.name:/ && !found {print $2; found=1}'
}
run_cohort() {
  local phase=$1 lto=$2 image entry marker stem
  shift 2
  local -a inputs=()
  for image in "$run_dir/native.hsaco" "$run_dir/$lto/pgr2-ab.hsaco" "$run_dir/$lto/pgr2-ab-rotate.hsaco"; do
    entry=$(symbol "$image")
    test -n "$entry"
    inputs+=("$image" "$entry")
  done
  stem="$receipts/row0-pgr2-rotation-lto-$lto-$phase"
  "$run_dir/k1-bench" --gfx942-register128 "$phase" "${inputs[@]}" "$@" | tee "$stem.raw.tsv"
  marker=verification_complete
  if [[ $phase == time ]]; then marker=postverification_complete; fi
  grep -Fqx verification_complete "$stem.raw.tsv"
  grep -Fqx "$marker" "$stem.raw.tsv"
  {
    printf 'cohort\tgfx942-hss-row0-rotation\tprefetch\t2\tdevice_lto\t%s\n' "$lto"
    awk -F '\t' 'BEGIN { OFS="\t" }
      function arm(slot) {
        if (slot == "original") return "native"
        if (slot == "scalar") return "pgr2-ab"
        if (slot == "wide") return "pgr2-ab-rotate"
        exit 2
      }
      $1=="verified" || $1=="postverified" { $4=arm($4) }
      $1=="sample" { $6=arm($6) }
      { print }
    ' "$stem.raw.tsv"
  } > "$stem.partial.tsv"
  mv "$stem.partial.tsv" "$stem.tsv"
}
for lto in off on; do run_cohort verify "$lto"; done
if [[ ${VERIFY_ONLY:-0} != 1 ]]; then
  for lto in off on; do
    run_cohort time "$lto" "${WARMUPS:-6}" "${ROUNDS:-18}" "${LAUNCHES_PER_SAMPLE:-20}"
  done
fi
```

Read the final `row0-pgr2-rotation-lto-*-time.tsv` files under the printed
receipt directory. These use `native`, `pgr2-ab`, and `pgr2-ab-rotate`
as arm names. Each completed time file includes both verification
markers. The raw TSV keeps the original runner slots for troubleshooting.
Compare the two LLVM arms within the same LTO setting, case and launch
route. Use the native arm as a separate reference. These existing timing
fixtures use 80 grouped records, K64 aligned, and a mixed group with K65
and misalignment. The local K1024 instruction-count proof is a separate
workload. [CPU instruction evidence](gfx942-k1-register-rotation.md)

## Checks completed locally

The current benchmark passed a strict HIP host build and the existing
input tests. All five images passed the same 22 CPU case/route checks per
image. Each matched 332,736 output values and preserved 82,066 padding
slots. The receipts also check output guards and argument-record bytes.
A focused mock confirmed all three output labels, both-LTO verify-first
ordering, all six arm position permutations and rejection of an
incomplete postverification. No GPU launch or timing was run locally.
