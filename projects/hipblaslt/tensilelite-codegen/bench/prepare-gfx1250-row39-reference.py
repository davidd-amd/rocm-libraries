# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Rebuild and verify the pinned native gfx1250 Equality solution 39."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory


PIN = "e5f73a02845b4d3458fb4cf7c590de2e0357948c"
CATALOG = Path(
    "projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/"
    "gfx1250/gfx1250_96cu/Equality/gfx1250_Cijk_Ailk_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml"
)
WRITER = Path("projects/hipblaslt/tensilelite")
CATALOG_SHA256 = "f89e07dd4778c2b8ae534165def6e39af8ff47ec0491ebe6859844b7a049b567"
WRITER_SHA256 = "692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c"
SOURCE_SHA256 = "59127a51ae1a042db9e1941709ab6e37fa797c3f079751c251a38ed17f16fa75"
NORMALIZED_SHA256 = "57f240ecaecb1196edd3ea31c97e7d7e44018059f87b2fd370d441ce413ccb91"
HSACO_SHA256 = "d7c25db074169aabc4b4ed34d4c0bd7ccf162c3fa5a240b766b0d215a0e275e0"

EMIT = """\
from pathlib import Path
import sys
import yaml

from tensilelite.Common import Architectures
Architectures.SUPPORTED_ISA = [(12, 5, 0)]
import codegen_harness as harness
from tensilelite.Common.Types import DebugConfig
from tensilelite.KernelWriterAssembly import KernelWriterAssembly
from tensilelite.create_library.run import generateKernelObjectsFromSolutions

catalog, excerpt, source = map(Path, sys.argv[1:])
data = yaml.safe_load(catalog.read_bytes())
data["Solutions"] = [row for row in data["Solutions"] if row["SolutionIndex"] == 39]
keys = [key for key, (index, _) in data["ExactLogic"] if index == 39]
if keys != [[64, 24, 128, 192]] or data["IndexOrder"] != [2, 3, 0, 1]:
    raise ValueError("the catalog lacks the pinned M64 N24 batch128 K192 key")
data["ExactLogic"] = [[keys[0], [0, 0.0]]]
excerpt.write_text(yaml.safe_dump(data, sort_keys=False))
with harness._isolated_globals():
    solution, = harness._solutions_from_logic_unguarded(excerpt)
    kernel, = generateKernelObjectsFromSolutions([solution])
    if kernel["SolutionUID"] != "0uZr0wJGaNrA":
        raise ValueError("the catalog did not resolve to the pinned row 39 kernel")
    writer = KernelWriterAssembly(harness.get_assembler(), DebugConfig())
    name, assembly, error = harness.emit_one_kernel(writer, kernel, canonical=False)
    if error or not assembly:
        raise RuntimeError(f"pinned writer failed to emit {name}: {error}")
source.write_text(assembly)
"""


def require_hash(path, expected):
    actual = sha256(path.read_bytes()).hexdigest()
    if actual != expected:
        raise ValueError(f"{path} has SHA-256 {actual}, expected {expected}")


def symbol(image, llvm, env):
    notes = subprocess.check_output([llvm / "llvm-readobj", "--notes", image], env=env, text=True)
    names = re.findall(r"^    \.name:\s+(\S+)\s*$", notes, re.MULTILINE)
    if len(names) != 1:
        raise ValueError("the pinned image must have one kernel name in the AMDGPU notes")
    return names[0]


def prepare(args):
    rocm = args.rocm_root.resolve()
    llvm = rocm / "lib/llvm/bin"
    env = dict(os.environ, ROCM_PATH=str(rocm), HIP_PATH=str(rocm),
               PYTHONHASHSEED="0", PYTHONDONTWRITEBYTECODE="1")
    writer = args.writer_root.resolve() / WRITER
    tests = writer / "tensilelite/Tests"
    for key, paths in (
        ("PATH", (rocm / "bin", llvm)),
        ("LD_LIBRARY_PATH", (rocm / "lib", llvm.parent / "lib")),
        ("PYTHONPATH", (writer, tests, tests / "unit/characterization/_codegen")),
    ):
        inherited = env.get(key)
        env[key] = os.pathsep.join(map(str, paths))
        if inherited:
            env[key] += os.pathsep + inherited
    output = args.output.resolve()
    if not output.exists():
        catalog = (args.catalog or args.writer_root / CATALOG).resolve()
        require_hash(catalog, CATALOG_SHA256)
        require_hash(writer / "tensilelite/KernelWriterAssembly.py", WRITER_SHA256)
        output.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(prefix=".row39-", dir=output.parent) as directory:
            work = Path(directory)
            raw = work / "original.s"
            normalized = work / "normalized.s"
            obj = work / "row39.o"
            image = work / "row39.hsaco"
            subprocess.run([args.writer_python, "-B", "-c", EMIT, catalog, work / "excerpt.yaml", raw],
                           env=env, check=True, stdout=sys.stderr)
            require_hash(raw, SOURCE_SHA256)
            source = raw.read_text()
            # ROCm 7.2.4 LLVM 22 spells these low-half conversion operands without .l.
            source = re.sub(r"^(v_cvt_f32_f16\s+v\d+,\s+v\d+)\.l(?=\s)", r"\1", source, flags=re.MULTILINE)
            source = re.sub(r"^(v_cvt_f16_f32\s+v\d+)\.l(?=,\s)", r"\1", source, flags=re.MULTILINE)
            normalized.write_text(source)
            require_hash(normalized, NORMALIZED_SHA256)
            subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx1250",
                            "-filetype=obj", normalized, "-o", obj], env=env, check=True)
            subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", obj, "-o", image], env=env, check=True)
            require_hash(image, HSACO_SHA256)
            try:
                output.hardlink_to(image)
            except FileExistsError:
                pass
    require_hash(output, HSACO_SHA256)
    return symbol(output, llvm, env)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--writer-root", type=Path, default=Path("."),
                        help=f"ROCm Libraries checkout at {PIN} for a fresh capture")
    parser.add_argument("--writer-python", default=sys.executable,
                        help="Python executable with compatible TensileLite dependencies and rocisa")
    parser.add_argument("--rocm-root", type=Path, default=Path("/opt/rocm"),
                        help="ROCm 7.2.4 SDK with lib/llvm/bin")
    parser.add_argument("--catalog", type=Path, help="optional intact copy of the pinned 96-CU Equality catalog")
    parser.add_argument("--output", type=Path, required=True, help="destination or existing pinned image")
    args = parser.parse_args()
    try:
        print(prepare(args))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
