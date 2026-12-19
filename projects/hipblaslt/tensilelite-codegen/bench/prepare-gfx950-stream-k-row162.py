# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Rebuild and verify the pinned TensileLite writer's gfx950 Stream-K row 162."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


CATALOG = Path(
    "projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/"
    "gfx950/gfx950/Origami/gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml"
)
WRITER = Path("projects/hipblaslt/tensilelite")
CATALOG_SHA256 = "63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d"
WRITER_SHA256 = "692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c"
ASSEMBLY_SHA256 = "3563d52a78f592e2c82480ab889e6219a471439e0a487c2c429bac461011dfd3"
OBJECT_SHA256 = "bdb922b5550fe865117453881a90aea85e832c4a42f481588a39fda3a32d56dd"
HSACO_SHA256 = "9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae"
WRITER_NAME = (
    "Cijk_Alik_Bjlk_HSS_BH_Bias_S_HA_S_SAV_UserArgs_"
    "My5-AjeakdqxuPMj8-wewt2N4ZldIo3gc2ZtAtG0uZ-0="
)
SYMBOL_SHA256 = "3905a4078388eef7cfa3a0186b1c382b4dc9d1b4d49cc7ed43c2102f05b265c7"

EMIT_ROW = """\
from pathlib import Path
import sys

from tensilelite.Common import Architectures

Architectures.SUPPORTED_ISA = [(9, 5, 0)]

import codegen_harness as harness
from tensilelite.Common.Types import DebugConfig
from tensilelite.ExecutionPolicy import hasHybridAssignment, isStreamK
from tensilelite.KernelWriterAssembly import KernelWriterAssembly
from tensilelite.create_library.run import generateKernelObjectsFromSolutions

catalog, assembly = map(Path, sys.argv[1:3])
with harness._isolated_globals():
    solution, = [
        row for row in harness._solutions_from_logic_unguarded(catalog)
        if row["SolutionIndex"] == 162
    ]
    kernel, = generateKernelObjectsFromSolutions([solution])
    if not (isStreamK(kernel) and hasHybridAssignment(kernel) and tuple(kernel["ISA"]) == (9, 5, 0)):
        raise ValueError("row 162 is not the pinned gfx950 hybrid Stream-K kernel")
    writer = KernelWriterAssembly(harness.get_assembler(), DebugConfig())
    name, source, error = harness.emit_one_kernel(writer, kernel, canonical=False)
    if error or not source or name != sys.argv[3]:
        raise RuntimeError(f"pinned writer could not emit row 162: {name}, {error}")
assembly.write_bytes(source.encode("utf-8"))
"""


def require_hash(path, expected):
    actual = sha256(path.read_bytes()).hexdigest()
    if actual != expected:
        raise ValueError(f"{path} has SHA-256 {actual}, expected {expected}")


def linked_symbol(image, llvm, env):
    notes = subprocess.check_output([llvm / "llvm-readobj", "--notes", image], env=env, text=True)
    symbols = []
    for line in notes.splitlines():
        label, _, value = line.strip().partition(":")
        if label == ".symbol" and value.strip().endswith(".kd"):
            symbols.append(value.strip().removesuffix(".kd"))
    if len(symbols) != 1 or sha256(symbols[0].encode()).hexdigest() != SYMBOL_SHA256:
        raise ValueError("the linked image is missing the exact row 162 kernel symbol")
    return symbols[0]


def prepare(args):
    output = args.output
    writer = args.writer_root / WRITER
    catalog = args.catalog or args.writer_root / CATALOG
    llvm = args.rocm_root / "lib/llvm/bin"
    tests = writer / "tensilelite/Tests"
    env = dict(os.environ, ROCM_PATH=str(args.rocm_root), HIP_PATH=str(args.rocm_root),
               PYTHONHASHSEED="0", PYTHONDONTWRITEBYTECODE="1")
    for key, paths in (
        ("PATH", (args.rocm_root / "bin", llvm)),
        ("LD_LIBRARY_PATH", (args.rocm_root / "lib", llvm.parent / "lib")),
        ("PYTHONPATH", (writer, tests, tests / "unit/characterization/_codegen")),
    ):
        inherited = env.get(key)
        env[key] = os.pathsep.join(map(str, paths))
        if inherited:
            env[key] += os.pathsep + inherited

    if output.exists():
        require_hash(output, HSACO_SHA256)
        return linked_symbol(output, llvm, env)
    require_hash(catalog, CATALOG_SHA256)
    require_hash(writer / "tensilelite/KernelWriterAssembly.py", WRITER_SHA256)

    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".row162-", dir=output.parent) as scratch:
        assembly, obj, image = (Path(scratch) / f"row162.{suffix}" for suffix in ("s", "o", "hsaco"))
        subprocess.run([args.writer_python, "-B", "-c", EMIT_ROW, catalog, assembly, WRITER_NAME],
                       env=env, check=True)
        require_hash(assembly, ASSEMBLY_SHA256)
        subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", assembly, "-o", obj], env=env, check=True)
        require_hash(obj, OBJECT_SHA256)
        subprocess.run([llvm / "ld.lld", "-shared", obj, "-o", image], env=env, check=True)
        require_hash(image, HSACO_SHA256)
        symbol = linked_symbol(image, llvm, env)
        try:
            output.hardlink_to(image)
        except FileExistsError:
            require_hash(output, HSACO_SHA256)
        return symbol


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--writer-root", type=Path, default=Path("."),
                        help="ROCm Libraries checkout at 507324fffa540b53e9e2d4da45ddce57742c5417 (build only)")
    parser.add_argument("--writer-python", default=sys.executable,
                        help="Python executable with the pinned writer's dependencies and rocisa")
    parser.add_argument("--rocm-root", type=Path, default=Path("/opt/rocm"),
                        help="ROCm 7.2.4 SDK root containing lib/llvm/bin")
    parser.add_argument("--catalog", type=Path, help="optional copy of the original, complete catalog")
    parser.add_argument("--output", type=Path, required=True, help="destination for the checked HSACO")
    args = parser.parse_args()
    try:
        symbol = prepare(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    print(f"{HSACO_SHA256}  {args.output}")
    print(symbol)


if __name__ == "__main__":
    main()
