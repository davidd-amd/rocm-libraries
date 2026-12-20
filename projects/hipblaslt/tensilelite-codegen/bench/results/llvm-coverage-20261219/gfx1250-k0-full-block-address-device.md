# Compare gfx1250 K0 full-block addressing on the GPU

Build one stock LLVM image and one with full-block addressing for
each device LTO setting. Both use the ordinary 32×32 K0 tile, 128
threads, wide A+B staging, scalar LDS reads and prefetch 2. The
comparison changes only whether the aligned loop computes addresses
directly for its full K blocks. The existing K0 runner checks CPU
GEMM, output padding and the installed hipBLASLt solution before
timing. Device measurements are pending.

## Build both pairs

Use the pinned ROCm 7.2.4 AMD LLVM 22 SDK and Clang 20.1.2 host
compiler. Run from the standalone generator directory with the
full-block addressing option in the checkout. Set `RUN_DIR` to a
fresh absolute directory and set the paths below for your installation.

```bash
set -euo pipefail
: "${RUN_DIR:?Set RUN_DIR to a fresh absolute directory}"
host_cxx=${CXX:-/usr/bin/clang++-20}
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
llvm_config=${LLVM_CONFIG:-$llvm/llvm-config}
mkdir -p "$RUN_DIR"
git rev-parse HEAD >"$RUN_DIR/source-commit.txt"
"$host_cxx" --version >"$RUN_DIR/host-compiler.txt"
"$llvm_config" --version >"$RUN_DIR/llvm-sdk.txt"
"$llvm/clang++" --version >"$RUN_DIR/device-clang.txt"

for arm in stock full-block; do
  enabled=OFF
  if [[ $arm == full-block ]]; then enabled=ON; fi
  for lto in off on; do
    tree=wide
    if [[ $lto == off ]]; then tree=wide-lto-off; fi
    cmake -S . -B "$RUN_DIR/build-$arm/$tree" -DBUILD_TESTING=OFF \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$host_cxx" \
      -DTL_LLVM_CONFIG="$llvm_config" -DTL_LLVM_DEVICE_CLANG="$llvm/clang++" \
      -DTL_ENABLE_LLVM_ORDINARY=ON -DTL_ENABLE_LLVM_LDS_PILOT=ON \
      -DTL_ENABLE_LLVM_K0_WIDE_STAGING=ON -DTL_LLVM_K0_WIDE_OPERAND=both \
      -DTL_ENABLE_LLVM_LTO="${lto^^}" -DTL_LLVM_BACKEND_OPT_LEVEL=2 \
      -DTL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING="$enabled"
  done
  python3 -B bench/gfx90a.py build --target gfx1250 --staging wide \
    --prefetch 2 --lto off --lto on --backend-opt 2 --generation-rounds 5 \
    --rocm "$rocm" --compiler "$host_cxx" --llvm-bin "$llvm" --llvm-config "$llvm_config" \
    --build-dir "$RUN_DIR/build-$arm" --output "$RUN_DIR/$arm"
  for tree in wide wide-lto-off; do
    rg -x "TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING:BOOL=$enabled" \
      "$RUN_DIR/build-$arm/$tree/CMakeCache.txt"
  done
done
```

Create one manifest per LTO setting. The merge checks the common
source and toolchain, the settings for each image, the shared YAML
and every artifact hash. The benchmark reads the geometry from this
manifest and checks the linked ELF layout again before launching.
The five generator rounds also produce a CPU generation, assembly
and link receipt for each arm.

```bash
python3 - "$RUN_DIR" <<'PY'
from hashlib import sha256
import json
from pathlib import Path
from shutil import copy2
import sys

root = Path(sys.argv[1])
arms = ("stock", "full-block")
manifests = {arm: json.loads((root / arm / "manifest.json").read_text()) for arm in arms}

def digest(path):
    return sha256(path.read_bytes()).hexdigest()

base = manifests["stock"]
for field in ("target", "source_commit", "source_dirty", "symbol", "toolchain", "requests"):
    if base[field] != manifests["full-block"][field]:
        raise SystemExit(f"builds differ in {field}")
if base["target"] != "gfx1250":
    raise SystemExit("expected gfx1250 builds")
request = base["requests"]["2"]
for arm in arms:
    if digest(root / arm / request["file"]) != request["sha256"]:
        raise SystemExit(f"prefetch-2 YAML hash mismatch for {arm}")

for lto in ("off", "on"):
    output = root / f"pair-lto-{lto}"
    output.mkdir()
    profiles = {}
    for arm in arms:
        item = manifests[arm]["profiles"][f"wide-p2-lto-{lto}"]
        expected = {"staging": "wide", "prefetch": 2, "lto": lto, "backend_opt": 2, "lds_bytes": 2048}
        if any(item.get(key) != value for key, value in expected.items()):
            raise SystemExit(f"unexpected {arm} profile for LTO {lto}")
        artifact = root / arm / item["file"]
        for extension, key in ((".s", "assembly_sha256"), (".o", "object_sha256"), (".hsaco", "sha256")):
            source = artifact.with_suffix(extension)
            if digest(source) != item[key]:
                raise SystemExit(f"artifact hash mismatch: {source}")
            copy2(source, output / f"{arm}{extension}")
        profiles[arm] = dict(item, file=f"{arm}.hsaco",
                             full_block_addressing=arm == "full-block",
                             geometry={"macro_tile": [32, 32], "threads": 128})
    if profiles["stock"]["sha256"] == profiles["full-block"]["sha256"]:
        raise SystemExit(f"LTO {lto} did not produce two distinct images")
    copy2(root / "stock" / request["file"], output / request["file"])
    paired = dict(base, geometry_schema=1, baseline="stock", profiles=profiles)
    (output / "manifest.json").write_text(json.dumps(paired, indent=2) + "\n")
PY
```

## Verify, then measure

The default device number is zero. Set `GPU_DEVICE` if you need a
different gfx1250 device. Use an installed hipBLASLt package that
selects solutions for these inputs. The runner records the library
version, algorithm index, kernel name and workspace for each case.
It checks the same installed solution again in the timed process.

```bash
device=${GPU_DEVICE:-0}
for lto in off on; do
  manifest="$RUN_DIR/pair-lto-$lto/manifest.json"
  python3 -B bench/gfx90a.py verify --rocm "$rocm" --compiler "$host_cxx" \
    --device "$device" --manifest "$manifest" --prefetch-fixtures \
    --output "$RUN_DIR/prefetch-verified-lto-$lto"
  python3 -B bench/gfx90a.py run --rocm "$rocm" --compiler "$host_cxx" \
    --device "$device" --manifest "$manifest" --case aligned --case long-k --case shifted-a \
    --time-hipblaslt --batch-timing --launches-per-sample 16 --warmups 8 --rounds 40 \
    --output "$RUN_DIR/timed-lto-$lto"
done
```

| Timed case | M × N × K | Path exercised |
| --- | --- | --- |
| `aligned` | 1024 × 1024 × 1024 | Full aligned groups with a short full-block drain |
| `long-k` | 512 × 1024 × 4096 | Many aligned prefetch groups |
| `shifted-a` | 1024 × 1024 × 1024 | Guarded route with A shifted by one FP16 element |

Before sampling, `run` checks the regular workload suite against
CPU GEMM and the installed library. It times all four arms in a
reproducibly shuffled order within each round. The runner uses the
seed 950 and adds `baseline-repeat` from the stock image to estimate
same-image variation. After sampling it checks the four outputs and
padding again. Each `results.json` ties the samples to its manifest
hash and the device and workload identities in `verification.json`.
Keep both files and the raw TSVs. Use the paired full-block versus
stock percentage and compare it with the same-image variation.

If the installed library lacks a verified solution for one of the
benchmark fixtures, repeat in a fresh output directory with
`--cpu-only` on both commands and omit `--time-hipblaslt`. That
campaign still proves numerical results and padding against CPU GEMM.
It reports the stock and candidate timings with the same-image
control. Keep any successful installed-library comparison as a
separate campaign.

## Local handoff proof

For both LTO modes, the stock and candidate YAML builds matched the
previously verified assembly, objects and code objects exactly.
A mock gfx1250 recovered all four arms in each of 40 shuffled rounds
through the existing host benchmark and Python verifier. The verifier
rejected 10 faults, including incorrect outputs before or after timing,
a changed installed solution, missing and duplicate samples, nonfinite
time, and a missing final output check. A changed code-object hash was
rejected before launch. GPU execution and timing are pending.
