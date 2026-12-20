#!/usr/bin/env bash
set -euo pipefail

repo=$(git rev-parse --show-toplevel)
out=${1:?pass a fresh output directory}
mkdir -p "$out"
runtime=${ROCM_PATH:-/opt/rocm}
llvm=${LLVM_BIN:-"$runtime/lib/llvm/bin"}
writer=${WRITER_TENSILELITE:?set the pinned writer checkout projects/hipblaslt/tensilelite directory}
writer_python=${WRITER_PYTHON:?set the pinned writer environment Python 3.12 executable}

catalog_pin=e5f73a02845b4d3458fb4cf7c590de2e0357948c
logic=projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full
rel=aldebaran/110CU/GridBased/aldebaran_Cijk_Alik_Bljk_HSS_BH_Bias_GG_HAH_SAV.yaml
git -C "$repo" show "$catalog_pin:$logic/$rel" > "$out/catalog.yaml"
printf '%s  %s\n' 8bbceb0cc1f80d9186b8029023e51645d410de1f08fad2ad87d5bb100c5aec30 \
  "$out/catalog.yaml" | sha256sum -c

cd "$out"
export ROCM_PATH="$runtime" HIP_PATH="$runtime"
export PATH="$runtime/bin:$llvm:$PATH" PYTHONHASHSEED=0 PYTHONDONTWRITEBYTECODE=1
export PYTHONPATH="$writer:$writer/Tensile/Tests:$writer/Tensile/Tests/unit/characterization/_codegen:${PYTHONPATH:-}"
"$writer_python" - <<'PY'
from pathlib import Path
from Tensile.Common import Architectures
import yaml

Architectures.SUPPORTED_ISA = [(9, 0, 10)]
import codegen_harness

catalog = yaml.safe_load(Path("catalog.yaml").read_bytes())
catalog["Solutions"] = [row for row in catalog["Solutions"] if row["SolutionIndex"] == 2]
assert len(catalog["Solutions"]) == 1
for key in ("ExactLogic", "RangeLogic"):
    if key in catalog:
        catalog[key] = []
Path("single.yaml").write_text(yaml.safe_dump(catalog, sort_keys=False))
(name, assembly, error), = codegen_harness.emit_kernels_from_logic("single.yaml", canonical=False, limit=1)
if error:
    raise RuntimeError(f"{name}: {error}")
Path("original.s").write_bytes(assembly.encode("utf-8"))
PY
"$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx90a -filetype=obj original.s -o original.o
"$llvm/ld.lld" -shared original.o -o original.hsaco
printf '%s  %s\n' 72d43d1d59bf7071be9809b53fabc9247d6b594ea8e21b6dda68a2120af29366 original.hsaco | sha256sum -c
