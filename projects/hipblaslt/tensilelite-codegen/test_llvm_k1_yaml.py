# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx942 grouped catalog intake and the standalone launch ABI."""

import argparse
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract
from test_llvm_k0_yaml_prefetch import assemble, verify_cdna_pair

CATALOG = """\
ArchitectureName: gfx942
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 0
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [1, 3, 2]
  Batched: true
  StridedBatched: true
  GroupedGemm: true
  SupportUserArgs: true
DefaultSolution:
  ISA: [9, 4, 2]
  WavefrontSize: 64
  DepthU: 32
  MatrixInstruction: [16, 16, 16, 1]
  MIWaveTile: [1, 1]
  PrefetchGlobalRead: 2
  LocalSplitU: 1
  GlobalSplitU: 1
  StreamK: 0
Solutions:
- SolutionIndex: 0
  MacroTile0: 16
  MacroTile1: 16
  WorkGroup: [16, 4, 1]
  NumThreads: 64
  MIWaveGroup: [1, 1]
- SolutionIndex: 2
  MacroTile0: 32
  MacroTile1: 16
  WorkGroup: [32, 4, 1]
  NumThreads: 128
  MIWaveGroup: [2, 1]
- SolutionIndex: 6
  MacroTile0: 32
  MacroTile1: 32
  WorkGroup: [32, 8, 1]
  NumThreads: 256
  MIWaveGroup: [2, 2]
"""

CASES = (
    (0, "k1", 64, 6528), (2, "k1-32x16-mfma16", 128, 7552), (6, "k1-32x32-mfma16", 256, 12928),
)


def verify_catalog(args, work):
    path = work / "grouped.yaml"
    env = dict(os.environ, PATH="")
    emit = [args.program, "--emit-k1-yaml", path]
    abi = ["--launch-abi", "standalone-v3"]
    expected = metadata_contract(assemble(args, args.reference, work / "original.o"))

    for cd_format in ("f32", "f16"):
        yaml = CATALOG if cd_format == "f32" else CATALOG.replace("DestDataType: 0", "DestDataType: 4")
        path.write_text(yaml)
        inspect = [args.program, "--inspect-k1-yaml", path]
        first = subprocess.check_output(inspect, env=env)
        require_equal_bytes(first, subprocess.check_output(inspect, env=env), "repeat grouped catalog report")
        report = json.loads(first)
        if (report["launch_abi"] != "standalone-v3" or report["architecture"] != "gfx942" or
                report["summary"]["accepted"] != len(CASES)):
            raise ValueError("grouped catalog report is missing the ABI, architecture, or admitted records")
        for row, (index, config, threads, lds) in zip(report["solutions"], CASES, strict=True):
            if (row["solution_index"], row["configuration"], row["workgroup_size"],
                row["prefetch_global_read"], row["cd_format"]) != (index, config, threads, 2, cd_format):
                raise ValueError(f"grouped catalog report selected the wrong request for index {index}")
            source, named = (work / f"{label}-{index}-{cd_format}.s" for label in ("catalog", "named"))
            subprocess.run([*emit, "--output", source, *abi, "--solution-index", str(index)], check=True, env=env)
            cd_option = ["--cd-format", "f16"] if cd_format == "f16" else []
            subprocess.run([args.program, "--emit-config", config, "--target", "gfx942", "--output", named,
                            *cd_option], check=True, env=env)
            expected["kernel"]["max_flat_workgroup_size"] = str(threads)
            verify_cdna_pair(args, source, named, expected, 144, lds, target="gfx942")

    rejected = work / "rejected.s"
    path.write_text(CATALOG)
    for options, reason in (
        ([], b"requires --launch-abi standalone-v3"),
        (["--launch-abi", "universal-v2"], b"requires --launch-abi standalone-v3"),
        ([*abi, *abi], b"Usage"),
    ):
        run = subprocess.run([*emit, "--output", rejected, *options], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"grouped emission accepted invalid launch ABI options {options}")
    wrong_target = subprocess.run([*emit, "--target", "gfx950", "--output", rejected, *abi],
                                  capture_output=True, env=env)
    if wrong_target.returncode == 0 or rejected.exists() or b"requires output target gfx942" not in wrong_target.stderr:
        raise ValueError("grouped catalog emission accepted an unsupported output target")
    ordinary = subprocess.run([args.program, "--emit-k0-yaml", path, "--output", rejected],
                              capture_output=True, env=env)
    if ordinary.returncode == 0 or rejected.exists() or b"GroupedGemm disabled" not in ordinary.stderr:
        raise ValueError("ordinary catalog emission accepted grouped user arguments")

    for old, new, reason in (
        ("  SupportUserArgs: true\n", "", b"GroupedGemm and SupportUserArgs"),
        ("GroupedGemm: true", "GroupedGemm: false", b"GroupedGemm and SupportUserArgs"),
        ("SolutionIndex: 2", "SolutionIndex: 0", b"exactly one solution with index 0"),
        ("ArchitectureName: gfx942", "ArchitectureName: gfx950", b"ArchitectureName must be gfx942"),
        ("ISA: [9, 4, 2]", "ISA: [9, 5, 0]", b"ISA does not match ArchitectureName gfx942"),
        ("  ISA: [9, 4, 2]\n", "", b"requires ISA"),
        ("StreamK: 0", "StreamK: 3", b"require StreamK: 0"),
        ("GlobalSplitU: 1", "GlobalSplitU: 2", b"require GlobalSplitU: 1"),
        ("LocalSplitU: 1", "LocalSplitU: 2", b"Unsupported K1 LocalSplitU"),
        ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1", b"requires PrefetchGlobalRead: 2"),
        ("MIWaveGroup: [1, 1]", "MIWaveGroup: [2, 1]", b"Unsupported K1 MIWaveGroup"),
        ("MacroTile0: 16", "MacroTile0: 64", b"Unsupported K1 YAML macro tile"),
        ("DataType: 4", "DataType: 7", b"requires FP16 A/B"),
        ("DestDataType: 0", "DestDataType: 7", b"matching FP32 or FP16 C/D"),
    ):
        path.write_text(CATALOG.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"grouped emission accepted catalog mutation {new!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda value: Path(value).resolve())
    args = parser.parse_args()
    with TemporaryDirectory(prefix="tl-k1-yaml-") as work:
        verify_catalog(args, Path(work))


if __name__ == "__main__":
    main()
