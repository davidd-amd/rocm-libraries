# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Rebuild and verify a pinned TensileLite writer gfx950 Stream-K kernel."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from typing import NamedTuple


CATALOG = Path(
    "projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full/"
    "gfx950/gfx950/Origami/gfx950_Cijk_Alik_Bjlk_HSS_BH_BiasS_HAS_SAV_UserArgs.yaml"
)
WRITER = Path("projects/hipblaslt/tensilelite")
CATALOG_SHA256 = "63d2e61aa113e22cfcfbe9b61a20726c53e2604120f93b01ecdb0e753a069d4d"
WRITER_SHA256 = "692309d307e753395390d40dc021fda6ce61e59d0a32656e5ebe57c1482b2f9c"
DEFAULT_ROW = 162


class ArtifactPins(NamedTuple):
    assembly: str
    object: str
    hsaco: str
    symbol: str
    writer_name: str | None = None
    catalog: Path = CATALOG
    catalog_sha256: str = CATALOG_SHA256


ROWS = {
    DEFAULT_ROW: ArtifactPins(
        assembly="3563d52a78f592e2c82480ab889e6219a471439e0a487c2c429bac461011dfd3",
        object="bdb922b5550fe865117453881a90aea85e832c4a42f481588a39fda3a32d56dd",
        hsaco="9db8a80bfe7bc559501e56cc30d55d5ad1a435dcf4630ed3e57d96e26936e0ae",
        symbol="3905a4078388eef7cfa3a0186b1c382b4dc9d1b4d49cc7ed43c2102f05b265c7",
        writer_name=("Cijk_Alik_Bjlk_HSS_BH_Bias_S_HA_S_SAV_UserArgs_"
                     "My5-AjeakdqxuPMj8-wewt2N4ZldIo3gc2ZtAtG0uZ-0="),
    ),
    180: ArtifactPins(
        assembly="36fec37ec0b998181187897802ec37e94b42fc101c40d1f4af7b3b90349e56ac",
        object="26ef95cb71dad67d1716c7ecde053bc6f2d88edf3c9c447574f5e48ffa1095a3",
        hsaco="9727b9ba73c119e87da7ac6c59af2926e407827230c4d25579564c96d5f1268b",
        symbol="cf13b14588901cba4e8b693250abe43cd13d9338f97fcb855c221be93e398635",
    ),
    181: ArtifactPins(
        assembly="b7b76b47c91a381a6f6df7d2894137eedee5cbe0d5aacd20a80d0e08e2689a09",
        object="7e92a5f539a93eaedc342049de4e08a990dbc0a02e1dcb6e7c592e41a2d65a80",
        hsaco="bdf06f968b96c22d2b8982b9c9522e611a2518323031beaf12094ed05609033d",
        symbol="8248a310bb81ea1bd42ca0fc137ab92b3c764ccbc3b4a541b7d7a98803bc78ed",
        writer_name=("Cijk_Alik_Bjlk_BBS_BH_Bias_HA_S_SAV_UserArgs_"
                     "MT3glffQ6_ggHyVl4DbEOa4G8yx_DX6rcmQ74G2txFcRFw="),
        catalog=CATALOG.with_name("gfx950_Cijk_Alik_Bjlk_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="8dfb2f839ca35762e7a26c0df4827dbcdcc42959050288c5525df3137e2c783e",
    ),
}


BBS_LAYOUTS = {
    "kn": (181, ROWS[181]),
    "kk": (193, ArtifactPins(
        assembly="255a41df985e7573fca3418a7d444ed43be43ce767f1bb158f7de4fc68119e33",
        object="6735762ba0bbdf7e776fcb8f8e7982567a2f72ca7dbe43308d420476f32da41c",
        hsaco="ced265e5aef651aed23390ac688c3cf31731abb464807220628ff80136fabd34",
        symbol="6353b7f358fbdab82a97b34073261c139f0ae1d8bd7ec8785deec13634d5cf52",
        writer_name=("Cijk_Alik_Bljk_BBS_BH_Bias_HA_S_SAV_UserArgs_"
                      "MT3iadv1dJjQzS_dRzgswHuY3Z46a7gHaUqTSe1OayqVH0="),
        catalog=CATALOG.with_name("gfx950_Cijk_Alik_Bljk_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="84487d48e4e95f90f2b064431311639a33ada8da8b3a9d8b4c05fb6832d519f7",
    )),
    "mk": (181, ArtifactPins(
        assembly="39e5a9b10fdf04d237b7a79a723d696785e134a2421b810836a04b559149e01d",
        object="307b6ed6102079928f73aa5f2a2ce517db5a8f508b8eca43cde8c218efc0c8ae",
        hsaco="90ac5605b7e114f2820908d74730245ecf6514f15cb10328533a01afdf80b9db",
        symbol="c174811a709d8c4d173ebc1b1e48970988a5703ad857176dc120ece5c6db713b",
        writer_name=("Cijk_Ailk_Bljk_BBS_BH_Bias_HA_S_SAV_UserArgs_"
                      "MT37s69Nzo8auCYrPbSZtt3UcGGRBCFcs4s4111pwRxSYE="),
        catalog=CATALOG.with_name("gfx950_Cijk_Ailk_Bljk_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="73a109bdf088e01feffffabf8eed18e6361e79254f3a7d0322de0daa536994b6",
    )),
    "mn": (162, ArtifactPins(
        assembly="ed6419dc31e55cb989fd8f36096e7621006fe6e19288bc4929d2f9053b018ee9",
        object="2df4f5cee2831dfdeebec845c63a98ab0cb5042d8e6cc68ec749db3b05ecce62",
        hsaco="6dfac836e1bee69d4bd4084247e62118311db95ba0358b0ba0efc719bbee01a0",
        symbol="75d44acf10efab960c506f34870c5c2fd5ac8f1f411f2dddc6f31e9181fab108",
        writer_name=("Cijk_Ailk_Bjlk_BBS_BH_Bias_HA_S_SAV_UserArgs_"
                      "MT3LU5CY5y3jED4GPqydg-gWfg0vc98IWyq0pzitkLAZTM="),
        catalog=CATALOG.with_name("gfx950_Cijk_Ailk_Bjlk_BBS_BH_BiasSB_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="8eb4030f78b6ceaf0542e95a5fdfcc51482a75921188594c9e353c27854e006c",
    )),
}


HHS_PACKED_LAYOUTS = {
    "mn": (153, ArtifactPins(
        assembly="4bdcbd9b8796383e48644d33945bffa8bb006b93ab5703b157556745d9b3b88d",
        object="34c0dc3d4ad0599f4b58d1fcf7fd63681615026c393de21d335ee8dc0a68b584",
        hsaco="3a8c616c20b89c5fe14be291dfcefbd52a1faa33427669e1e702abf9e68e1160",
        symbol="4e9fee8c3df75e01e83fc4842970916031ca2a0ed5b98fc1b26d395f7734fb6a",
        catalog=CATALOG.with_name("gfx950_Cijk_Ailk_Bjlk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="c70f14de5f5e340f7a9f614f0a9b7fd4faeec336cb2fc78be91653835173bf47",
    )),
    "mk": (180, ArtifactPins(
        assembly="943785467093355bd0b82e2f0b5ee0a1ab6dbced4efb0fb8b6ed83589011cc86",
        object="0947a948d6fb73523ac700ef6a757fa0c0fda29fb4dd4e3d88bfcabbbbaf0b78",
        hsaco="7523f94e8c0cc45f3e0c08c78515962ff893ace247d7a451a2d81a3a71aa3879",
        symbol="3973fdc893d49e473900e776b9ebfa5d72561adc0da7251552badd352a3c2343",
        catalog=CATALOG.with_name("gfx950_Cijk_Ailk_Bljk_HHS_BH_BiasSH_HAS_SAV_UserArgs.yaml"),
        catalog_sha256="3847e0f2bb2144318ab8f487ee6e3277f6caec58c7037f09d07ca2bd611fb710",
    )),
}


def emit_row_source(row, check_writer_name):
    name_guard = " or name != sys.argv[3]" if check_writer_name else ""
    return f"""\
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
        if row["SolutionIndex"] == {row}
    ]
    kernel, = generateKernelObjectsFromSolutions([solution])
    if not (isStreamK(kernel) and hasHybridAssignment(kernel) and tuple(kernel["ISA"]) == (9, 5, 0)):
        raise ValueError("row {row} is not the pinned gfx950 hybrid Stream-K kernel")
    writer = KernelWriterAssembly(harness.get_assembler(), DebugConfig())
    name, source, error = harness.emit_one_kernel(writer, kernel, canonical=False)
    if error or not source{name_guard}:
        raise RuntimeError(f"pinned writer could not emit row {row}: {{name}}, {{error}}")
assembly.write_bytes(source.encode("utf-8"))
"""


# Older benchmark runbooks import this exact source string.
EMIT_ROW = emit_row_source(DEFAULT_ROW, check_writer_name=True)


def require_hash(path, expected):
    actual = sha256(path.read_bytes()).hexdigest()
    if actual != expected:
        raise ValueError(f"{path} has SHA-256 {actual}, expected {expected}")


def linked_symbol(image, llvm, env, row, expected):
    notes = subprocess.check_output([llvm / "llvm-readobj", "--notes", image], env=env, text=True)
    symbols = []
    for line in notes.splitlines():
        label, _, value = line.strip().partition(":")
        if label == ".symbol" and value.strip().endswith(".kd"):
            symbols.append(value.strip().removesuffix(".kd"))
    if len(symbols) != 1 or sha256(symbols[0].encode()).hexdigest() != expected:
        raise ValueError(f"the linked image is missing the exact row {row} kernel symbol")
    return symbols[0]


def prepare(args, row, pins):
    output = args.output
    writer = args.writer_root / WRITER
    catalog = args.catalog or args.writer_root / pins.catalog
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
        require_hash(output, pins.hsaco)
        return linked_symbol(output, llvm, env, row, pins.symbol)
    require_hash(catalog, pins.catalog_sha256)
    require_hash(writer / "tensilelite/KernelWriterAssembly.py", WRITER_SHA256)

    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=f".row{row}-", dir=output.parent) as scratch:
        assembly, obj, image = (Path(scratch) / f"row{row}.{suffix}" for suffix in ("s", "o", "hsaco"))
        emitter = emit_row_source(row, check_writer_name=pins.writer_name is not None)
        writer_command = [args.writer_python, "-B", "-c", emitter, catalog, assembly]
        if pins.writer_name is not None:
            writer_command.append(pins.writer_name)
        subprocess.run(writer_command, env=env, check=True)
        require_hash(assembly, pins.assembly)
        subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", assembly, "-o", obj], env=env, check=True)
        require_hash(obj, pins.object)
        subprocess.run([llvm / "ld.lld", "-shared", obj, "-o", image], env=env, check=True)
        require_hash(image, pins.hsaco)
        symbol = linked_symbol(image, llvm, env, row, pins.symbol)
        try:
            output.hardlink_to(image)
        except FileExistsError:
            require_hash(output, pins.hsaco)
        return symbol


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    reference = parser.add_mutually_exclusive_group()
    reference.add_argument("--row", type=int, choices=ROWS, default=DEFAULT_ROW,
                           help=f"pinned solution index (default {DEFAULT_ROW})")
    reference.add_argument("--bbs-layout", choices=BBS_LAYOUTS,
                           help="pinned BBS original selected by operand layout")
    reference.add_argument("--hhs-packed-layout", choices=HHS_PACKED_LAYOUTS,
                           help="pinned HHS packed-workspace original selected by operand layout")
    parser.add_argument("--writer-root", type=Path, default=Path("."),
                        help="ROCm Libraries checkout at 507324fffa540b53e9e2d4da45ddce57742c5417 (build only)")
    parser.add_argument("--writer-python", default=sys.executable,
                        help="Python executable with the pinned writer's dependencies and rocisa")
    parser.add_argument("--rocm-root", type=Path, default=Path("/opt/rocm"),
                        help="ROCm 7.2.4 SDK root containing lib/llvm/bin")
    parser.add_argument("--catalog", type=Path, help="optional copy of the original, complete catalog")
    parser.add_argument("--output", type=Path, required=True, help="destination for the checked HSACO")
    args = parser.parse_args()
    if args.hhs_packed_layout:
        row, pins = HHS_PACKED_LAYOUTS[args.hhs_packed_layout]
    elif args.bbs_layout:
        row, pins = BBS_LAYOUTS[args.bbs_layout]
    else:
        row, pins = args.row, ROWS[args.row]
    try:
        symbol = prepare(args, row, pins)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    print(f"{pins.hsaco}  {args.output}")
    print(symbol)


if __name__ == "__main__":
    main()
