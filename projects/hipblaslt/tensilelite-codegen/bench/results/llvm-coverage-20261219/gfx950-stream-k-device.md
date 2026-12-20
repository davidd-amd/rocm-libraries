# Verify gfx950 Stream-K catalog kernels

The HIP runner compares the pinned TensileLite writer and the current LLVM
generator on one gfx950 device. Each image must match the CPU for every
logical D element and every valid FP32 partial slot. D padding, the outer
guards on D, workspace and flags, and the queue and arrival state must also
match. These commands run correctness checks only.

| Catalog row | Output tile | DepthU | Parts | Workspace group | Aligned M × N × K, batch, grid | Batched edge and K tail, batch, grid |
|---|---|---:|---:|---:|---|---|
| 31 | 160 × 32 | 32 | 2 | 1 | 320 × 32 × 128, 1, 4 | 321 × 35 × 65, 2, 9 |
| 111 | 160 × 32 | 64 | 3 | 1 | 320 × 32 × 448, 1, 6 | 321 × 35 × 257, 2, 9 |
| 166 | 128 × 32 | 128 | 4 | 4 | 256 × 32 × 1280, 1, 8 | 257 × 35 × 513, 2, 11 |
| 170 | 96 × 32 | 128 | 4 | 1 | 192 × 32 × 1280, 1, 8 | 193 × 35 × 513, 2, 11 |
| 175 | 64 × 32 | 128 | 4 | 2 | 128 × 32 × 1280, 1, 8 | 129 × 35 × 513, 2, 11 |
| 181 | 32 × 32 | 128 | 4 | 1 | 64 × 32 × 1280, 1, 8 | 65 × 35 × 513, 2, 11 |

Both cases use FP16 A/B, FP32 C/D, alpha 0.5 and beta 2. The edge case
keeps both operand bases, leading strides and batch strides aligned to
16 bytes so the vectors emitted by the original kernels are valid. Each profile uses
a 256-thread workgroup and the all-partial schedule. The four-part rows
use an order-sensitive FP32 sum in the batched case to catch changes to
the fold. Rows 166 and 175 also use distinct exact FP32 values for each
valid workspace slot in the aligned case. That detects using the wrong
packing even if final D is correct. The runner loads both ELF symbols
and decodes workspace slots using the selected output tile and group size.

## Build the runner and LLVM candidates

Use a checkout containing the new HIP runner mode and gfx950 catalog
selection. Run the blocks in one Bash shell from the repository root.
Use the ROCm 7.2.4 development SDK and a compatible HIP/hipBLASLt runtime.
The original code objects below were assembled and linked using AMD LLVM 22.0.0git
from the ROCm 7.2.4 SDK at revision `f58b06dce1f9c15707c5f808fd002e18c2accf7e`.
The runner was compiled with Clang 20.

```bash
set -euo pipefail
repo=$(git rev-parse --show-toplevel)
component="$repo/projects/hipblaslt/tensilelite-codegen"
sdk=${LLVM_SDK:-/opt/rocm-7.2.4}
runtime=${ROCM_PATH:-/opt/rocm}
llvm="$sdk/lib/llvm/bin"
llvm_config=${LLVM_CONFIG:-"$llvm/llvm-config"}
host_cxx=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d /tmp/gfx950-stream-k-catalog.XXXXXX)
pin=507324fffa540b53e9e2d4da45ddce57742c5417
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
catalog_path="$logic/gfx950/gfx950/Origami/gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml"
catalog="$out/catalog.yaml"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
rows=(31 111 166 170 175 181)
git -C "$repo" show "$pin:$catalog_path" > "$catalog"
printf '%s  %s\n' 63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d "$catalog" | sha256sum --check
"$host_cxx" --version | tee "$out/host-cxx.txt"
"$llvm_config" --version | tee "$out/llvm-config.txt"
"$llvm/clang++" --version | tee "$out/device-clang.txt"
grep -F 'f58b06dce1f9c15707c5f808fd002e18c2accf7e' "$out/device-clang.txt"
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
  mkdir -p "$out/$lto"
  cmake -S "$component" -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$host_cxx" -DTL_LLVM_CONFIG="$llvm_config" \
    -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" -DTL_ENABLE_LLVM_ORDINARY=ON \
    -DTL_ENABLE_LLVM_LDS_PILOT=ON -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON \
    -DTL_LLVM_BACKEND_OPT_LEVEL=2 -DTL_ENABLE_LLVM_LTO="$lto"
  cmake --build "$build" --target generator-llvm-ordinary --parallel "${BUILD_JOBS:-2}"
  for row in "${rows[@]}"; do
    case "$row" in
      31) parts=2 ;;
      111) parts=3 ;;
      166|170|175|181) parts=4 ;;
    esac
    base="$out/$lto/row-$row"
    for label in first repeat; do
      "$build/generator-llvm-ordinary" --emit-k0-yaml "$catalog" \
        --output "$base-$label.s" --solution-index "$row" --stream-k-parts "$parts"
    done
    cmp "$base-first.s" "$base-repeat.s"
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj \
      "$base-first.s" -o "$base.o"
    "$llvm/ld.lld" -shared --no-undefined "$base.o" -o "$base.hsaco"
  done
done
```

## Prepare the original writer code objects

Copy the validated writer artifacts from the machine that captured them
or build them with the pinned source. Set `ROW31_ORIGINAL`, `ROW111_ORIGINAL`,
`ROW166_ORIGINAL`, `ROW170_ORIGINAL`, `ROW175_ORIGINAL` or `ROW181_ORIGINAL` to the copied files when available.

```bash
if [[ -n ${ROW31_ORIGINAL:-} ]]; then cp "$ROW31_ORIGINAL" "$out/original-31.hsaco"; fi
if [[ -n ${ROW111_ORIGINAL:-} ]]; then cp "$ROW111_ORIGINAL" "$out/original-111.hsaco"; fi
if [[ -n ${ROW166_ORIGINAL:-} ]]; then cp "$ROW166_ORIGINAL" "$out/original-166.hsaco"; fi
if [[ -n ${ROW170_ORIGINAL:-} ]]; then cp "$ROW170_ORIGINAL" "$out/original-170.hsaco"; fi
if [[ -n ${ROW175_ORIGINAL:-} ]]; then cp "$ROW175_ORIGINAL" "$out/original-175.hsaco"; fi
if [[ -n ${ROW181_ORIGINAL:-} ]]; then cp "$ROW181_ORIGINAL" "$out/original-181.hsaco"; fi
```

For a rebuild, check out `$pin` separately. The script below uses the writer
callback from the existing row 162 capture helper with the catalog index
changed and checks against the exact original binary hashes afterward.

```bash
if [[ ! -f "$out/original-31.hsaco" || ! -f "$out/original-111.hsaco" ||
      ! -f "$out/original-166.hsaco" || ! -f "$out/original-170.hsaco" ||
      ! -f "$out/original-175.hsaco" || ! -f "$out/original-181.hsaco" ]]; then
  writer="$out/writer"
  git -C "$repo" worktree add --detach "$writer" "$pin"
  package="$writer/projects/hipblaslt/tensilelite"
  tests="$package/tensilelite/Tests"
  (cd "$package" && ROCM_PATH="$sdk" uv sync)
  printf '%s  %s\n' 692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c \
    "$package/tensilelite/KernelWriterAssembly.py" | sha256sum --check
  for row in "${rows[@]}"; do
    base="$out/original-$row"
    [[ ! -f "$base.hsaco" ]] || continue
    PATH="$sdk/bin:$llvm:$PATH" ROCM_PATH="$sdk" HIP_PATH="$sdk" PYTHONHASHSEED=0 \
      PYTHONPATH="$package:$tests:$tests/unit/characterization/_codegen${PYTHONPATH:+:$PYTHONPATH}" \
      LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/llvm/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
      "$package/.venv/bin/python" -B - "$component/bench/prepare-gfx950-stream-k-row162.py" \
      "$row" "$catalog" "$base.s" <<'PYTHON'
import runpy
import sys

helper, row, catalog, assembly = sys.argv[1:]
source = runpy.run_path(helper)["EMIT_ROW"]
source = source.replace('row["SolutionIndex"] == 162', f'row["SolutionIndex"] == {int(row)}')
source = source.replace(" or name != sys.argv[3]", "")
sys.argv = [helper, catalog, assembly]
exec(source)
PYTHON
    "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx950 -filetype=obj "$base.s" -o "$base.o"
    "$llvm/ld.lld" -shared "$base.o" -o "$base.hsaco"
  done
fi

printf '%s  %s\n' \
  09aeae18027fbbed94804da238d02496b7914091089d3bcb7f171a4dfc158f3d "$out/original-31.hsaco" \
  b933851087fb61f82fc9910047ff3797483133735ae242ec81138fcc94d8aa93 "$out/original-111.hsaco" \
  b90ba1ed9db127b2e41c6829d8c5b8215805deb4c577fd719863998de29b0487 "$out/original-166.hsaco" \
  5cc206b94167ecd2cdfe6c61b4bb05ab7d1f891260dcfc9fd1e0cb0a9fcf9e63 "$out/original-170.hsaco" \
  cfb3a910785ffe4a4bf2e43be550b290afa4f0bace4022aa4f04e2b83210100e "$out/original-175.hsaco" \
  1345ab9eab3b6e7637d391a3b504f6ec461fb99742fd06e20d028924bb9150de "$out/original-181.hsaco" \
  | sha256sum --check
```

## Run correctness on gfx950

```bash
for lto in OFF ON; do
  for row in "${rows[@]}"; do
    original="$out/original-$row.hsaco"
    candidate="$out/$lto/row-$row.hsaco"
    original_symbol=$("$llvm/llvm-readobj" --notes "$original" | awk '/^    \.name:/ && !n++ {print $2}')
    llvm_symbol=$("$llvm/llvm-readobj" --notes "$candidate" | awk '/^    \.name:/ && !n++ {print $2}')
    test -n "$original_symbol" && test -n "$llvm_symbol"
    "$out/k0-bench" --stream-k-catalog verify "$row" \
      "$original" "$original_symbol" "$candidate" "$llvm_symbol" | tee "$out/$lto/row-$row.verify.log"
    test "$(grep -c '^stream_k_catalog_verified' "$out/$lto/row-$row.verify.log")" -eq 4
  done
done
```

The mode exits nonzero on the first mismatch. Each successful log has one
`stream_k_catalog_profile` record, two `stream_k_catalog_problem` records
and four `stream_k_catalog_verified` records, one per image and workload.

## Local evidence

- Compiled and linked the HIP runner with Clang 20 and ROCm 7.2.4 under
  `-Wall -Wextra -Werror`. Five new CLI rejection cases and the three
  existing row 162 CLI forms returned their expected diagnostics.
- The same two cases per row passed bounds-checked rocJitsu for the exact
  pinned writer, device LTO off and device LTO on. All eighteen runs checked
  complete D, valid partial slots, workspace guards and queue/arrival
  state. The replay additionally checked the shared HIP fixture's
  reduced CPU reference against a per-cell dot product and the schedule
  packet against independently derived values. The scalar-layout
  control fails at workspace slot 16 for both packed rows.
- Both device LTO settings emitted byte-identical assembly across two
  runs of each row. The linked originals and candidates match all 41
  argument records in the 216-byte version-3 packet, 8-byte kernarg
  alignment, wave size 64 and workgroup limit 256. The original note's
  format version is 1.1 and LLVM's is 1.2.
- The existing row 162 fixture's batched cancellation and dense outputs
  matched the previous CPU expectations bit-for-bit at two, three and
  four parts. Row 162 command names and argument order are unchanged.
- Pinned writer images matched their recorded SHA-256 hashes. Hardware
  runs for these six catalog rows are pending.
