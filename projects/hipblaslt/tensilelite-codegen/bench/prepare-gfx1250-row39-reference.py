# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Rebuild and verify pinned native gfx1250 Equality solutions 30, 39 and 641."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from typing import NamedTuple


PIN = "e5f73a02845b4d3458fb4cf7c590de2e0357948c"
CATALOG_DIR = Path(
    "projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/"
    "gfx1250/gfx1250_96cu/Equality"
)
WRITER = Path("projects/hipblaslt/tensilelite")
A_M_CATALOG = (
    "gfx1250_Cijk_Ailk_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml",
    "f89e07dd4778c2b8ae534165def6e39af8ff47ec0491ebe6859844b7a049b567",
)
A_K_CATALOG = (
    "gfx1250_Cijk_Alik_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml",
    "fa2b49a14d4dd8e91f674eb8d21e01c92ddaad7d5c48784891b98b39bfcc86c9",
)
WRITER_SHA256 = "692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c"


class Reference(NamedTuple):
    catalog: tuple[str, str]
    key: tuple[int, int, int, int]
    uid: str
    source: str
    normalized: str
    image: str


REFERENCES = {
    30: Reference(
        A_M_CATALOG,
        (128, 24, 128, 64), "0uZr0wJElzbp",
        "a129e4dc206927ffb44b1a1ee05b50442cb80028ee59d892807f02441e324fec",
        "4b7611f60000df0532ab4f2cb1065d1bcc2a8d56bf50be650c7bc0cb72643c19",
        "11e99188345565f12dffd1f85515485e9981fe8693f4fd1867da80c50889c1cc",
    ),
    39: Reference(
        A_M_CATALOG,
        (64, 24, 128, 192), "0uZr0wJGaNrA",
        "59127a51ae1a042db9e1941709ab6e37fa797c3f079751c251a38ed17f16fa75",
        "57f240ecaecb1196edd3ea31c97e7d7e44018059f87b2fd370d441ce413ccb91",
        "d7c25db074169aabc4b4ed34d4c0bd7ccf162c3fa5a240b766b0d215a0e275e0",
    ),
    641: Reference(
        A_K_CATALOG,
        (32, 146, 1, 10243), "0uZr0wRJzBU6",
        "773eb1a804aaf8142060a75eb6df82a142be93beb14db96609dc4e9fd1728f30",
        "900c49f3d06512690c651510e9171f127a0c1888c079463861dff2342c5527cf",
        "b8ed35d7636c63dfd1edbf7c4ca310d42266b218d437f1c7d13e18e8f96ad5b8",
    ),
}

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

catalog, excerpt, source = map(Path, sys.argv[1:4])
solution_index = int(sys.argv[4])
uid = sys.argv[5]
expected_key = [int(value) for value in sys.argv[6:]]
data = yaml.safe_load(catalog.read_bytes())
data["Solutions"] = [row for row in data["Solutions"] if row["SolutionIndex"] == solution_index]
keys = [key for key, (index, _) in data["ExactLogic"] if index == solution_index]
if keys != [expected_key] or data["IndexOrder"] != [2, 3, 0, 1]:
    raise ValueError(f"the catalog lacks the pinned row {solution_index} key {expected_key}")
data["ExactLogic"] = [[keys[0], [0, 0.0]]]
excerpt.write_text(yaml.safe_dump(data, sort_keys=False))
with harness._isolated_globals():
    solution, = harness._solutions_from_logic_unguarded(excerpt)
    kernel, = generateKernelObjectsFromSolutions([solution])
    if kernel["SolutionUID"] != uid:
        raise ValueError(f"the catalog did not resolve to the pinned row {solution_index} kernel")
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
    reference = REFERENCES[args.row]
    if not output.exists():
        catalog_name, catalog_hash = reference.catalog
        catalog = (args.catalog or args.writer_root / CATALOG_DIR / catalog_name).resolve()
        require_hash(catalog, catalog_hash)
        require_hash(writer / "tensilelite/KernelWriterAssembly.py", WRITER_SHA256)
        output.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(prefix=f".row{args.row}-", dir=output.parent) as directory:
            work = Path(directory)
            raw = work / "original.s"
            normalized = work / "normalized.s"
            obj = work / "reference.o"
            image = work / "reference.hsaco"
            subprocess.run([args.writer_python, "-B", "-c", EMIT, catalog, work / "excerpt.yaml", raw,
                            str(args.row), reference.uid, *map(str, reference.key)],
                           env=env, check=True, stdout=sys.stderr)
            require_hash(raw, reference.source)
            source = raw.read_text()
            # ROCm 7.2.4 LLVM 22 spells these low-half conversion operands without .l.
            source = re.sub(r"^(v_cvt_f32_f16\s+v\d+,\s+v\d+)\.l(?=\s)", r"\1", source, flags=re.MULTILINE)
            source = re.sub(r"^(v_cvt_f16_f32\s+v\d+)\.l(?=,\s)", r"\1", source, flags=re.MULTILINE)
            normalized.write_text(source)
            require_hash(normalized, reference.normalized)
            subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx1250",
                            "-filetype=obj", normalized, "-o", obj], env=env, check=True)
            subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", obj, "-o", image], env=env, check=True)
            require_hash(image, reference.image)
            try:
                output.hardlink_to(image)
            except FileExistsError:
                pass
    require_hash(output, reference.image)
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
    parser.add_argument("--row", type=int, choices=REFERENCES, default=39, help="pinned Equality solution index")
    parser.add_argument("--output", type=Path, required=True, help="destination or existing pinned image")
    args = parser.parse_args()
    try:
        print(prepare(args))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
