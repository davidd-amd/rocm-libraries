# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx942 and gfx90a grouped catalog intake and the standalone launch ABI."""

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract
from test_llvm_k0_yaml_prefetch import (
    add_gfx90a_replay_arguments, assemble, gfx942_fp8_metadata, replay_gfx90a,
    validate_gfx90a_replay_arguments, verify_cdna_pair,
)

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
    if wrong_target.returncode == 0 or rejected.exists() or b"K1 YAML emission requires output target" not in wrong_target.stderr:
        raise ValueError("grouped catalog emission accepted an unsupported output target")
    ordinary = subprocess.run([args.program, "--emit-k0-yaml", path, "--output", rejected],
                              capture_output=True, env=env)
    if ordinary.returncode == 0 or rejected.exists() or b"GroupedGemm disabled" not in ordinary.stderr:
        raise ValueError("ordinary catalog emission accepted grouped user arguments")

    for old, new, reason in (
        ("  SupportUserArgs: true\n", "", b"GroupedGemm and SupportUserArgs"),
        ("GroupedGemm: true", "GroupedGemm: false", b"GroupedGemm and SupportUserArgs"),
        ("SolutionIndex: 2", "SolutionIndex: 0", b"exactly one solution with index 0"),
        ("ArchitectureName: gfx942", "ArchitectureName: gfx950", b"ArchitectureName must be gfx90a or gfx942"),
        ("ISA: [9, 4, 2]", "ISA: [9, 5, 0]", b"ISA does not match ArchitectureName gfx942"),
        ("  ISA: [9, 4, 2]\n", "", b"requires ISA"),
        ("StreamK: 0", "StreamK: 3", b"require StreamK: 0"),
        ("GlobalSplitU: 1", "GlobalSplitU: 2", b"require GlobalSplitU: 1"),
        ("LocalSplitU: 1", "LocalSplitU: 2", b"Unsupported K1 LocalSplitU"),
        ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1", b"requires PrefetchGlobalRead: 2"),
        ("MIWaveGroup: [1, 1]", "MIWaveGroup: [2, 1]", b"Unsupported K1 MIWaveGroup"),
        ("MacroTile0: 16", "MacroTile0: 48", b"Unsupported K1 YAML macro tile"),
        ("DataType: 4", "DataType: 7", b"requires FP16 A/B"),
        ("DestDataType: 0", "DestDataType: 7", b"matching FP32 or FP16 C/D"),
    ):
        path.write_text(CATALOG.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"grouped emission accepted catalog mutation {new!r}")


GFX90A_CATALOG = """\
ArchitectureName: gfx90a
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 0
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [3, 1, 2]
  TransposeA: true
  TransposeB: false
  Batched: true
  StridedBatched: true
  GroupedGemm: true
  SupportUserArgs: true
  UseBeta: true
  UseBias: 1
  BetaOnlyUseBias: false
  BiasDataTypeList: [0, 4]
  UseScaleAlphaVec: 1
  Activation: true
  ActivationType: hipblaslt_all
  HighPrecisionAccumulate: true
DefaultSolution:
  ActivationFused: true
  ISA: [9, 0, 10]
  WavefrontSize: 64
  DepthU: 32
  MatrixInstruction: [16, 16, 16, 1]
  MIWaveTile: [1, 1]
  PrefetchGlobalRead: 2
  LocalSplitU: 1
  GlobalSplitU: 1
  StreamK: 0
  WorkGroupMapping: 8
  WorkGroupMappingXCC: 1
  WorkGroupMappingXCCGroup: -1
  AssertFree0ElementMultiple: 1
  AssertFree1ElementMultiple: 1
  AssertSummationElementMultiple: 1
Solutions:
- SolutionIndex: 2
  MacroTile0: 32
  MacroTile1: 32
  WorkGroup: [32, 8, 1]
  NumThreads: 256
  MIWaveGroup: [2, 2]
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
"""


def verify_gfx90a_catalog(args, work):
    path = work / "grouped-gfx90a.yaml"
    path.write_text(GFX90A_CATALOG)
    env = dict(os.environ, PATH="")
    emit = [args.program, "--emit-k1-yaml", path]
    abi = ["--launch-abi", "standalone-v3"]
    index = ["--solution-index", "2"]
    source, named = work / "catalog-gfx90a.s", work / "named-gfx90a.s"
    subprocess.run([*emit, "--output", source, *abi, *index], check=True, env=env)
    subprocess.run([args.program, "--emit-config", "k1-32x32-mfma16", "--target", "gfx90a",
                    "--output", named, "--operand-layout", "b-k"], check=True, env=env)
    expected = metadata_contract(assemble(args, args.reference, work / "original.o"))
    expected["kernel"]["max_flat_workgroup_size"] = "256"
    verify_cdna_pair(args, source, named, expected, 144, 12928, target="gfx90a")
    if args.rocjitsu_runner:
        replay_gfx90a(args, source.with_suffix(".o"), expected,
                      "--k1-operand-layout", "gfx90a", "b-k", "32x32", "f16", "f32")

    command = [args.program, "--inspect-k1-yaml", path]
    first = subprocess.check_output(command, env=env)
    require_equal_bytes(first, subprocess.check_output(command, env=env), "repeat gfx90a grouped catalog report")
    report = json.loads(first)
    row, = report["solutions"]
    if (report["architecture"], report["launch_abi"], row["status"], row["solution_index"],
        row["configuration"], row["a_contiguous_axis"], row["b_contiguous_axis"], row["cd_format"]) != (
            "gfx90a", "standalone-v3", "accepted", 2, "k1-32x32-mfma16", "K", "K", "f32"):
        raise ValueError("gfx90a grouped catalog report failed to identify the verified launch contract")

    repeat = work / "catalog-gfx90a-explicit.s"
    subprocess.run([*emit, "--target", "gfx90a", "--output", repeat, *abi, *index], check=True, env=env)
    require_equal_bytes(source.read_bytes(), repeat.read_bytes(), "explicit output target")
    rejected = work / "rejected.s"
    run = subprocess.run([*emit, "--target", "gfx942", "--output", rejected, *abi, *index],
                         capture_output=True, env=env)
    if run.returncode == 0 or rejected.exists() or b"output target must match ArchitectureName" not in run.stderr:
        raise ValueError("gfx90a grouped catalog allowed a mismatched output target")

    for old, new, reason in (
        ("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]", b"ProblemType.TransposeA"),
        ("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]", b"K-contiguous A and B"),
        ("DestDataType: 0", "DestDataType: 7", b"matching FP32 or FP16 C/D"),
        ("UseBeta: true", "UseBeta: false", b"standalone v3 beta"),
        ("UseBias: 1", "UseBias: 0", b"standalone v3 beta"),
        ("UseBias: 1", "UseBias: 1\n  UseUniversalArgs: false", b"standalone v3 beta"),
        ("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0", b"standalone v3 beta"),
        ("Activation: true", "Activation: false", b"standalone v3 beta"),
        ("ActivationFused: true", "ActivationFused: false", b"GridBased schedule"),
        ("ActivationFused: true", "ActivationFused: true\n  UseUniversalArgs: false", b"GridBased schedule"),
        ("WorkGroupMapping: 8", "WorkGroupMapping: 7", b"GridBased schedule"),
        ("MacroTile0: 32", "MacroTile0: 16", b"32x32 MFMA16"),
    ):
        path.write_text(GFX90A_CATALOG.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected, *abi, *index], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx90a grouped emission accepted catalog mutation {new!r}")


def verify_gfx90a_hhs_catalog(args, work):
    fixture = (GFX90A_CATALOG.replace("ArchitectureName: gfx90a", "ArchitectureName: gfx90a\nLibraryType: GridBased")
               .replace("DestDataType: 0", "DestDataType: 4")
               .replace("GlobalSplitU: 1", """GlobalSplitU: 1
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  StaggerU: 0
  StaggerUStride: 0
  StaggerUMapping: 1""")
               .replace("NumThreads: 256", "NumThreads: 256\n  SourceSwap: true"))
    path = work / "gfx90a-hhs.yaml"
    path.write_text(fixture)
    env = dict(os.environ, PATH="")
    source, named, legacy = (work / f"hhs-{kind}.s" for kind in ("catalog", "named", "legacy"))
    config = "k1-32x32-mfma16-hhs"
    named_cli = [args.program, "--emit-config", config, "--target", "gfx90a", "--output"]
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    index = ["--solution-index", "2"]
    abi = ["--launch-abi", "standalone-v3"]
    subprocess.run([*emit, source, *abi, *index], check=True, env=env)
    subprocess.run([*named_cli, named], check=True, env=env)
    subprocess.run([args.program, "--emit-config", "k1-32x32-mfma16", "--target", "gfx90a",
                    "--output", legacy, "--operand-layout", "b-k", "--cd-format", "f16"], check=True, env=env)
    require_equal_bytes(named.read_bytes().partition(b".amdgpu_metadata")[0],
                        legacy.read_bytes().partition(b".amdgpu_metadata")[0], "gfx90a HHS K1 code and descriptor")
    expected = metadata_contract(assemble(args, args.reference, work / "hhs-reference.o"))
    expected["kernel"]["max_flat_workgroup_size"] = "256"
    expected["args"] = [{**field, "value_type": "f16"} if field["name"] in ("C", "D") else field
                        for field in expected["args"]]
    verify_cdna_pair(args, source, named, expected, 144, 12928, target="gfx90a")
    if args.rocjitsu_runner:
        replay_gfx90a(args, source.with_suffix(".o"), expected,
                      "--k1-operand-layout", "gfx90a", "b-k", "32x32", "f16", "f16")
        replay_gfx90a(args, source.with_suffix(".o"), expected, "--gfx90a-k1-hhs-workspace")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path], env=env))
    row, = report["solutions"]
    if (row["status"], row["configuration"], row["cd_format"], report["launch_abi"]) != (
            "accepted", config, "f16", "standalone-v3"):
        raise ValueError("gfx90a grouped catalog did not select the typed FP16 ABI")

    rejected = work / "hhs-rejected.s"
    mismatch = [args.program, "--emit-config", config, "--target", "gfx942", "--output", rejected]
    for options in (mismatch,
                    [*named_cli, rejected, "--operand-layout", "a-free", "--depth-u", "64", "--prefetch", "1"],
                    [*named_cli, rejected, "--prefetch", "1"],
                    [*named_cli, rejected, "--ab-format", "bf16"]):
        run = subprocess.run(options, capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx90a HHS named configuration accepted {options}")
    for options in ([], ["--launch-abi", "universal-v2"]):
        run = subprocess.run([*emit, rejected, *index, *options], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or b"requires --launch-abi" not in run.stderr:
            raise ValueError("gfx90a HHS selection accepted an unverified packet version")
    for old, new, reason in (
        ("LibraryType: GridBased", "LibraryType: Equality", b"GridBased v3 launch packet"),
        ("GlobalSplitUCoalesced: false", "GlobalSplitUCoalesced: true", b"non-coalesced single-split"),
        ("SourceSwap: true", "SourceSwap: false", b"non-coalesced single-split"),
        ("StaggerU: 0", "StaggerU: 32", b"single-split schedule and stagger settings"),
        ("WorkGroupMapping: 8", "WorkGroupMapping: 1", b"GridBased schedule"),
        ("UseBias: 1", "UseBias: 0", b"standalone v3 beta"),
        ("StaggerUMapping: 1", "StaggerUMapping: 1\n  InternalSupportParams: {KernArgsVersion: 2}",
         b"GridBased v3 launch packet"),
    ):
        path.write_text(fixture.replace(old, new, 1))
        run = subprocess.run([*emit, rejected, *index, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx90a HHS catalog accepted {new!r} with {run.stderr!r}")

    depth64 = fixture.replace("DepthU: 32", "DepthU: 64").replace("SolutionIndex: 2", "SolutionIndex: 126")
    depth64_index = ["--solution-index", "126"]
    for cd in ("f16", "f32"):
        narrow = cd == "f16"
        path.write_text(depth64 if narrow else depth64.replace("DestDataType: 4", "DestDataType: 0"))
        chosen = config if narrow else "k1-32x32-mfma16"
        source, named = (work / f"depth64-{cd}-{kind}.s" for kind in ("catalog", "named"))
        subprocess.run([*emit, source, *abi, *depth64_index], check=True, env=env)
        subprocess.run([args.program, "--emit-config", chosen, "--target", "gfx90a", "--output", named,
                        "--operand-layout", "b-k", "--depth-u", "64"], check=True, env=env)
        packet = {**expected, "args": [
            {**field, "value_type": cd} if field["name"] in ("C", "D") else field
            for field in expected["args"]]}
        verify_cdna_pair(args, source, named, packet, 144, 25856, target="gfx90a")
        report = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path], env=env))
        row, = report["solutions"]
        if (row["status"], row["configuration"], row["depth_u"], row["cd_format"]) != (
                "accepted", chosen, 64, cd):
            raise ValueError("gfx90a DepthU64 report omitted the typed grouped configuration")
        if args.rocjitsu_runner:
            replay_gfx90a(args, source.with_suffix(".o"), packet,
                          "--k1-operand-layout", "gfx90a", "b-k", "32x32", "f16", cd)
    path.write_text(depth64.replace("DepthU: 64", "DepthU: 128"))
    run = subprocess.run([*emit, rejected, *abi, *depth64_index], capture_output=True, env=env)
    if run.returncode == 0 or rejected.exists() or b"Unsupported K1 depth_u" not in run.stderr:
        raise ValueError("gfx90a grouped emission accepted an unverified reduction depth")

    a_free = fixture.replace(
        "IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]").replace(
        "TransposeA: true", "TransposeA: false").replace(
        "NumThreads: 256", "NumThreads: 256\n  GlobalWriteVectorWidth: 1")
    for cd, chosen in (("f16", config), ("f32", "k1-32x32-mfma16")):
        catalog = a_free if cd == "f16" else a_free.replace("DestDataType: 4", "DestDataType: 0")
        packet = {**expected, "args": [
            {**field, "value_type": cd} if field["name"] in ("C", "D") else field
            for field in expected["args"]]}
        for layout, b_axis, deep_index in (("a-free-b-k", "K", 86), ("a-free", "N", 90)):
            source_catalog = catalog if b_axis == "K" else catalog.replace(
                "IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]").replace(
                "TransposeB: false", "TransposeB: true")
            for depth, lds in ((32, 12928), (64, 25856)):
                index_value = 2 if depth == 32 else deep_index
                path.write_text(source_catalog.replace("SolutionIndex: 2", f"SolutionIndex: {index_value}")
                                .replace("DepthU: 32", f"DepthU: {depth}"))
                source, named = (work / f"{layout}-{cd}-{depth}-{kind}.s" for kind in ("catalog", "named"))
                subprocess.run([*emit, source, *abi, "--solution-index", str(index_value)], check=True, env=env)
                depth_option = ["--depth-u", "64"] if depth == 64 else []
                subprocess.run([args.program, "--emit-config", chosen, "--target", "gfx90a",
                                "--output", named, "--operand-layout", layout, *depth_option], check=True, env=env)
                verify_cdna_pair(args, source, named, packet, 144, lds, target="gfx90a")
                row, = json.loads(subprocess.check_output(
                    [args.program, "--inspect-k1-yaml", path], env=env))["solutions"]
                if (row["status"], row["configuration"], row["depth_u"], row["cd_format"],
                    row["a_contiguous_axis"], row["b_contiguous_axis"]) != (
                        "accepted", chosen, depth, cd, "M", b_axis):
                    raise ValueError(f"gfx90a grouped {layout} {cd} DepthU{depth} selected the wrong launch contract")
                if args.rocjitsu_runner:
                    replay_gfx90a(args, source.with_suffix(".o"), packet,
                                  "--k1-operand-layout", "gfx90a", layout, "32x32", "f16", cd)
        for old, new, reason in (
            ("DepthU: 32", "DepthU: 128", b"Unsupported K1 depth_u"),
            ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 4", b"scalar output stores"),
        ):
            path.write_text(catalog.replace(old, new))
            run = subprocess.run([*emit, rejected, *abi, *index], capture_output=True, env=env)
            if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
                raise ValueError(f"gfx90a A-free {cd} accepted unverified catalog field {new!r}")

    verify_gfx90a_compact_catalog(args, work, fixture, expected)


def verify_gfx90a_compact_catalog(args, work, fixture, expected):
    compact = (fixture.replace("UseBias: 1", "UseBias: 0")
               .replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: []")
               .replace("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0")
               .replace("Activation: true", "Activation: false")
               .replace("ActivationType: hipblaslt_all", "ActivationType: none")
               .replace("SourceSwap: true", "SourceSwap: true\n  GlobalWriteVectorWidth: 1"))
    catalog = work / "gfx90a-compact.yaml"
    emit = [args.program, "--emit-k1-yaml", catalog, "--output"]
    index = ["--solution-index", "2"]
    abi = ["--launch-abi", "standalone-v3-104"]
    for cd in ("f32", "f16"):
        typed = compact if cd == "f16" else compact.replace("DestDataType: 4", "DestDataType: 0")
        config = "k1-32x32-mfma16" + ("-hhs" if cd == "f16" else "") + "-compact"
        metadata = {**expected, "kernel": {**expected["kernel"], "kernarg_segment_size": "104"}, "args": [
            {**field, "value_type": cd} if field["name"] in ("C", "D") else field
            for field in expected["args"] if int(field["offset"]) < 104]}
        for layout, a_axis, b_axis in (("b-k", "K", "K"), ("a-free-b-k", "M", "K"), ("a-free", "M", "N")):
            selection = typed
            if a_axis == "M":
                selection = selection.replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]").replace(
                    "TransposeA: true", "TransposeA: false")
            if b_axis == "N":
                selection = selection.replace("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]").replace(
                    "TransposeB: false", "TransposeB: true")
            deep_index = {"b-k": 126, "a-free-b-k": 86, "a-free": 90}[layout]
            for depth, lds in ((32, 12928), (64, 25856)):
                index_value = 2 if depth == 32 else deep_index
                catalog.write_text(selection.replace("SolutionIndex: 2", f"SolutionIndex: {index_value}")
                                   .replace("DepthU: 32", f"DepthU: {depth}"))
                source, named = (work / f"compact-{cd}-{layout}-{depth}-{kind}.s" for kind in ("catalog", "named"))
                subprocess.run([*emit, source, *abi, "--solution-index", str(index_value)], check=True)
                depth_option = ["--depth-u", "64"] if depth == 64 else []
                subprocess.run([args.program, "--emit-config", config, "--target", "gfx90a", "--output", named,
                                "--operand-layout", layout, *depth_option], check=True)
                verify_cdna_pair(args, source, named, metadata, 104, lds)
                if args.rocjitsu_runner:
                    replay_gfx90a(args, source.with_suffix(".o"), metadata, "--gfx90a-k1-compact", cd, layout)
                row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", catalog]))["solutions"]
                if (row["status"], row["configuration"], row["launch_abi"], row["kernarg_bytes"], row["argument_fields"],
                    row["cd_format"], row["a_contiguous_axis"], row["b_contiguous_axis"], row["depth_u"]) != (
                        "accepted", config, "standalone-v3-104", 104, 22, cd, a_axis, b_axis, depth):
                    raise ValueError("gfx90a compact K1 inspector returned the wrong launch contract")
    rejected = work / "compact-rejected.s"
    for content, packet, reason in (
        (compact, "standalone-v3", b"requires --launch-abi standalone-v3-104"),
        (fixture, "standalone-v3-104", b"requires --launch-abi standalone-v3"),
        (compact.replace("DepthU: 32", "DepthU: 128"), "standalone-v3-104", b"Unsupported K1 depth_u"),
    ):
        catalog.write_text(content)
        run = subprocess.run([*emit, rejected, "--launch-abi", packet, *index], capture_output=True)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx90a compact K1 accepted an unsupported source or packet: {run.stderr!r}")


def verify_gfx942_compact_catalog(args, work):
    common = (GFX90A_CATALOG.replace("ArchitectureName: gfx90a", "ArchitectureName: gfx942\nLibraryType: FreeSize")
              .replace("ISA: [9, 0, 10]", "ISA: [9, 4, 2]")
              .replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
              .replace("TransposeA: true", "TransposeA: false")
              .replace("UseBias: 1", "UseBias: 0")
              .replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: []")
              .replace("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0")
              .replace("Activation: true", "Activation: false")
              .replace("ActivationType: hipblaslt_all", "ActivationType: none")
              .replace("WorkGroupMapping: 8", "WorkGroupMapping: 1")
              .replace("GlobalSplitU: 1", """GlobalSplitU: 1
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  StaggerU: 0
  StaggerUStride: 0
  StaggerUMapping: 1""")
              .replace("NumThreads: 256", "NumThreads: 256\n  SourceSwap: false\n  GlobalWriteVectorWidth: 1")
              .replace("SolutionIndex: 2", "SolutionIndex: 4"))
    catalog = work / "gfx942-compact.yaml"
    emit = [args.program, "--emit-k1-yaml", catalog, "--output"]
    idx = ["--solution-index", "4"]
    abi = ["--launch-abi", "standalone-v3-104"]
    expected = metadata_contract(assemble(args, args.reference, work / "gfx942-compact-reference.o"))
    source_aliases = {
        0: (87, "0uR2vqQgdik2", "0uR2vqSX61xq"),
        1: (88, "0uR2vqQgfJh3", "0uR2vqSXMkUv"),
        2: (89, "0uR2vqQgt2rE", "0uR2vqSWk3to"),
        3: (90, "0uR2vqQgnOcj", "0uR2vqSWuaW6"),
        4: (94, "0uR2vqQg38uu", "0uR2vqSXYHtr"),
        7: (106, "0uR2vqQg9l0n", "0uR2vqSWDvtp"),
        8: (107, "0uR2vqQgEALd", "0uR2vqSWGsRJ"),
        33: (256, "0uR2vqQbIL0b", "0uR2vqSR6S3f"),
        34: (257, "0uR2vqQbU2g4", "0uR2vqSRhoYf"),
        35: (258, "0uR2vqQatc1F", "0uR2vqSS6Eyz"),
        36: (259, "0uR2vqQaUmZW", "0uR2vqSRDDzn"),
        37: (263, "0uR2vqQbHJ8g", "0uR2vqSR2Nrh"),
        40: (275, "0uR2vqQawAM4", "0uR2vqSQ6eao"),
        41: (276, "0uR2vqQbBU0H", "0uR2vqSQZZhV"),
        66: (408, "0uR2vqQXNo0I", "0uR2vqSMpYJ8"),
        67: (409, "0uR2vqQXWpkK", "0uR2vqSMWA04"),
        68: (410, "0uR2vqQX4oCY", "0uR2vqSMVSqj"),
        69: (411, "0uR2vqQWXunB", "0uR2vqSNZXKq"),
        70: (414, "0uR2vqQWWU5M", "0uR2vqSMZDTJ"),
        72: (422, "0uR2vqQWFMJb", "0uR2vqSLhqIS"),
        73: (423, "0uR2vqQWfyAk", "0uR2vqSLUEdH"),
    }
    for cd in ("f32", "f16"):
        typed = common if cd == "f32" else common.replace("DestDataType: 0", "DestDataType: 4")
        for index, m, n, threads, depth, lds, read_a, read_b in (
                (0, 16, 16, 64, 32, 6528, 1, 4), (1, 16, 16, 64, 32, 6528, 8, 4), (2, 32, 16, 128, 32, 7552, 8, 4),
                (4, 32, 32, 256, 32, 12928, 4, 4), (33, 16, 16, 64, 64, 12928, 1, 8), (34, 16, 16, 64, 64, 12928, 8, 8),
                (35, 32, 16, 128, 64, 15104, 8, 8), (37, 32, 32, 256, 64, 25856, 8, 8),
                (66, 16, 16, 64, 128, 25856, 1, 8), (67, 16, 16, 64, 128, 25856, 8, 8), (68, 32, 16, 128, 128, 30208, 8, 8),
                (70, 32, 32, 256, 128, 51712, 8, 8), (3, 64, 16, 256, 32, 13824, 8, 2),
                (7, 16, 64, 256, 32, 14464, 1, 4), (8, 16, 64, 256, 32, 14464, 2, 4), (36, 64, 16, 256, 64, 27648, 8, 4),
                (40, 16, 64, 256, 64, 28800, 1, 8), (41, 16, 64, 256, 64, 28800, 4, 8), (69, 64, 16, 256, 128, 55296, 8, 8),
                (72, 16, 64, 256, 128, 57600, 1, 8), (73, 16, 64, 256, 128, 57600, 8, 8)):
            shape = f"{m}x{n}"
            selection = (typed.replace("SolutionIndex: 4", f"SolutionIndex: {index}")
                         .replace("MacroTile0: 32", f"MacroTile0: {m}")
                         .replace("MacroTile1: 32", f"MacroTile1: {n}")
                         .replace("DepthU: 32", f"DepthU: {depth}")
                         .replace("NumThreads: 256", f"NumThreads: {threads}")
                         .replace("WorkGroup: [32, 8, 1]", f"WorkGroup: [{m}, {threads // m}, 1]")
                         .replace("MIWaveGroup: [2, 2]", f"MIWaveGroup: [{m // 16}, {n // 16}]")
                         .replace("SourceSwap: false", f"SourceSwap: false\n  GlobalReadVectorWidthA: {read_a}"
                                  f"\n  GlobalReadVectorWidthB: {read_b}"))
            catalog.write_text(selection)
            config = f"k1-{shape}-mfma16" + ("-hhs" if cd == "f16" else "") + "-compact"
            source, named = (work / f"gfx942-compact-{index}-{cd}-{suffix}.s" for suffix in ("catalog", "named"))
            subprocess.run([*emit, source, *abi, "--solution-index", str(index)], check=True)
            depth_option = ["--depth-u", str(depth)] if depth > 32 else []
            subprocess.run([args.program, "--emit-config", config, "--target", "gfx942", "--output", named,
                            *depth_option], check=True)
            metadata = {**expected, "kernel": {**expected["kernel"], "kernarg_segment_size": "104",
                                               "max_flat_workgroup_size": str(threads)}, "args": [
                {**field, "value_type": cd} if field["name"] in ("C", "D") else field
                for field in expected["args"] if int(field["offset"]) < 104]}
            verify_cdna_pair(args, source, named, metadata, 104, lds, target="gfx942")
            row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", catalog]))["solutions"]
            if (row["status"], row["configuration"], row["launch_abi"], row["kernarg_bytes"], row["argument_fields"],
                row["a_contiguous_axis"], row["b_contiguous_axis"], row["depth_u"], row["workgroup_size"]) != (
                    "accepted", config, "standalone-v3-104", 104, 22, "M", "K", depth, threads):
                raise ValueError("gfx942 compact selector returned an unexpected launch contract")
            alias_index, hhs_uid, hss_uid = source_aliases.get(index, (0, "", ""))
            alias_uid = hhs_uid if cd == "f16" else hss_uid
            if alias_uid:
                alias_yaml = (selection.replace(f"SolutionIndex: {index}",
                                                f"SolutionIndex: {alias_index}\n  SolutionUID: {alias_uid}")
                              .replace("SourceSwap: false", "SourceSwap: true\n  StoreVectorWidth: 1"
                                       "\n  StoreRemapVectorWidth: 0\n  1LDSBuffer: 0"))
                catalog.write_text(alias_yaml)
                alias_source = work / f"gfx942-compact-source-swap-{alias_index}-{cd}.s"
                alias = ["--solution-index", str(alias_index)]
                subprocess.run([*emit, alias_source, *abi, *alias], check=True)
                require_equal_bytes(source.read_bytes(), alias_source.read_bytes(), alias_source)
                if index == 0:
                    denied = work / "gfx942-compact-source-swap-rejected.s"
                    for old, changed in (
                        (alias_uid, "unproved"),
                        ("SourceSwap: true", "SourceSwap: false"),
                        ("StoreVectorWidth: 1", "StoreVectorWidth: 4"),
                        ("StoreRemapVectorWidth: 0", "StoreRemapVectorWidth: 4"),
                        ("1LDSBuffer: 0", "1LDSBuffer: 1"),
                        ("1LDSBuffer: 0", "1LDSBuffer: 0\n  NonTemporalA: 4"),
                        ("1LDSBuffer: 0", "1LDSBuffer: 0\n  MIArchVgpr: true"),
                        ("1LDSBuffer: 0", "1LDSBuffer: 0\n  ActivationFuncCall: true"),
                        ("WorkGroupMapping: 1", "WorkGroupMapping: 8"),
                        ("GlobalReadVectorWidthA: 1", "GlobalReadVectorWidthA: 8"),
                    ):
                        catalog.write_text(alias_yaml.replace(old, changed))
                        failure = subprocess.run([*emit, denied, *abi, *alias], capture_output=True)
                        if failure.returncode == 0 or denied.exists():
                            raise ValueError(f"gfx942 compact source alias admitted {changed!r}")
                    catalog.write_text(alias_yaml)
                    failure = subprocess.run([*emit, denied, "--launch-abi", "standalone-v3", *alias], capture_output=True)
                    if failure.returncode == 0 or denied.exists():
                        raise ValueError("gfx942 compact source alias admitted the full launch packet")
            if index in (0, 1, 8, 33, 34, 37, 41, 66, 67, 70, 73):
                if index in (37, 70):
                    variant = selection.replace("GlobalReadVectorWidthB: 8", "GlobalReadVectorWidthB: 4")
                    reason = b"requires B read width 8"
                else:
                    variant = selection.replace(f"GlobalReadVectorWidthA: {read_a}", "GlobalReadVectorWidthA: 16")
                    reason = b"requires the catalog read widths" if n == 64 else b"verified A read width"
                rejected_width = work / "gfx942-compact-wrong-width.s"
                catalog.write_text(variant)
                run = subprocess.run([*emit, rejected_width, *abi, "--solution-index", str(index)], capture_output=True)
                if run.returncode == 0 or rejected_width.exists() or reason not in run.stderr:
                    raise ValueError("gfx942 compact selector admitted an unverified source vector width")
    rejected = work / "gfx942-compact-rejected.s"
    for old, new, reason in (
        ("WorkGroupMapping: 1", "WorkGroupMapping: 8", b"FreeSize schedule"),
        ("SourceSwap: false", "SourceSwap: true", b"non-coalesced single-split"),
        ("IndexAssignmentsA: [0, 3, 2]", "IndexAssignmentsA: [3, 0, 2]", b"A contiguous along M"),
        ("DepthU: 32", "DepthU: 256", b"Unsupported K1 depth_u"),
        ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 2", b"scalar output stores"),
    ):
        catalog.write_text(common.replace(old, new))
        run = subprocess.run([*emit, rejected, *abi, *idx], capture_output=True)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 compact selector admitted {new!r}: {run.stderr!r}")


def verify_gfx942_full_deep_catalog(args, work):
    common = (CATALOG.replace("ArchitectureName: gfx942", "ArchitectureName: gfx942\nLibraryType: FreeSize")
              .replace("DepthU: 32", "DepthU: 64")
              .replace("  SupportUserArgs: true", """  SupportUserArgs: true
  HighPrecisionAccumulate: true
  UseBeta: true
  UseBias: 1
  BetaOnlyUseBias: true
  BiasDataTypeList: [0, 4]
  BiasSrc: D
  UseScaleAlphaVec: 1
  Activation: true
  ActivationType: hipblaslt_all""")
              .replace("  GlobalSplitU: 1", """  GlobalSplitU: 1
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  StaggerU: 0
  StaggerUStride: 0
  StaggerUMapping: 1
  SourceSwap: false
  ActivationFused: true
  WorkGroupMapping: 1
  WorkGroupMappingXCC: 1
  WorkGroupMappingXCCGroup: -1
  AssertFree0ElementMultiple: 1
  AssertFree1ElementMultiple: 1
  AssertSummationElementMultiple: 1
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  GlobalReadVectorWidthA: 8
  GlobalReadVectorWidthB: 8
  GlobalWriteVectorWidth: 1"""))
    path = work / "gfx942-full-depth64.yaml"
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    abi = ["--launch-abi", "standalone-v3"]
    reference = metadata_contract(assemble(args, args.reference, work / "gfx942-full-depth64-reference.o"))
    for deep in (64, 128):
        depth_fixture = common.replace("DepthU: 64", f"DepthU: {deep}")
        for width_b in (8, 1):
            width_fixture = depth_fixture.replace("GlobalReadVectorWidthB: 8", f"GlobalReadVectorWidthB: {width_b}")
            for cd in ("f32", "f16"):
                path.write_text(width_fixture if cd == "f32" else width_fixture.replace("DestDataType: 0", "DestDataType: 4")
                                .replace("BetaOnlyUseBias: true", "BetaOnlyUseBias: false"))
                info = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))
                for row, (index, name, threads, lds) in zip(info["solutions"], CASES, strict=True):
                    if width_b == 1 and threads == 256:
                        if row["status"] != "rejected":
                            raise ValueError("gfx942 full 32x32 accepted an unverified scalar B read")
                        continue
                    if (row["status"], row["solution_index"], row["configuration"], row["workgroup_size"],
                            row["depth_u"], row["cd_format"], row["a_contiguous_axis"], row["b_contiguous_axis"]) != (
                            "accepted", index, name, threads, deep, cd, "K", "N"):
                        raise ValueError(f"gfx942 full DepthU{deep} selected the wrong contract for row {index}")
                    source, named = (work / f"gfx942-full-depth{deep}-{index}-{cd}-b{width_b}-{suffix}.s"
                                     for suffix in ("catalog", "named"))
                    subprocess.run([*emit, source, *abi, "--solution-index", str(index)], check=True)
                    cd_option = ["--cd-format", "f16"] if cd == "f16" else []
                    subprocess.run([args.program, "--emit-config", name, "--target", "gfx942", "--output", named,
                                    "--depth-u", str(deep), *cd_option], check=True)
                    metadata = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads)},
                                "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                                         for field in reference["args"]]}
                    depth64_lds = 12928 if threads == 64 else 2 * lds
                    verify_cdna_pair(args, source, named, metadata, 144, depth64_lds * (deep // 64), target="gfx942")

    rectangular_cases = (
        (4, 64, 16, 32, 4, 2, 13824), (5, 64, 16, 32, 4, 1, 13824), (10, 16, 64, 32, 2, 8, 14464),
        (31, 64, 16, 64, 8, 4, 27648), (32, 64, 16, 64, 8, 1, 27648), (37, 16, 64, 64, 4, 8, 28800),
        (55, 64, 16, 128, 8, 8, 55296), (56, 64, 16, 128, 8, 1, 55296), (59, 16, 64, 128, 8, 8, 57600),
    )
    for index, m, n, depth, width_a, width_b, lds in rectangular_cases:
        fixture = (common.split("Solutions:", 1)[0].replace("DepthU: 64", f"DepthU: {depth}")
                   .replace("GlobalReadVectorWidthA: 8", f"GlobalReadVectorWidthA: {width_a}")
                   .replace("GlobalReadVectorWidthB: 8", f"GlobalReadVectorWidthB: {width_b}"))
        fixture += f"""Solutions:
- SolutionIndex: {index}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: [{m}, {256 // m}, 1]
  NumThreads: 256
  MIWaveGroup: [{m // 16}, {n // 16}]
"""
        name = f"k1-{m}x{n}-mfma16"
        for cd in ("f32", "f16"):
            path.write_text(fixture if cd == "f32" else fixture.replace("DestDataType: 0", "DestDataType: 4")
                            .replace("BetaOnlyUseBias: true", "BetaOnlyUseBias: false"))
            row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
            if (row["status"], row["configuration"], row["workgroup_size"], row["depth_u"], row["cd_format"]) != (
                    "accepted", name, 256, depth, cd):
                raise ValueError(f"gfx942 grouped rectangular row {index} selected the wrong contract")
            source, named = (work / f"gfx942-full-rectangular-{index}-{cd}-{suffix}.s"
                             for suffix in ("catalog", "named"))
            subprocess.run([*emit, source, *abi, "--solution-index", str(index)], check=True)
            depth_option = ["--depth-u", str(depth)] if depth != 32 else []
            cd_option = ["--cd-format", "f16"] if cd == "f16" else []
            subprocess.run([args.program, "--emit-config", name, "--target", "gfx942", "--output", named,
                            *depth_option, *cd_option], check=True)
            metadata = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"},
                        "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                                 for field in reference["args"]]}
            verify_cdna_pair(args, source, named, metadata, 144, lds, target="gfx942")
        # Same shape and packet with unverified source widths or depth must fail before emission.
        for wrong, reason in (
                (fixture.replace(f"GlobalReadVectorWidthA: {width_a}", "GlobalReadVectorWidthA: 16"),
                 b"requires the catalog read widths"),
                (fixture.replace(f"DepthU: {depth}", "DepthU: 256"), b"require DepthU 32, 64, or 128")):
            path.write_text(wrong)
            rejected_rectangular = work / "gfx942-full-rectangular-rejected.s"
            run = subprocess.run([*emit, rejected_rectangular, *abi, "--solution-index", str(index)],
                                 capture_output=True)
            if run.returncode == 0 or rejected_rectangular.exists() or reason not in run.stderr:
                raise ValueError(f"gfx942 grouped rectangular row {index} returned {run.stderr!r} for {reason!r}")

    rejected = work / "gfx942-full-depth64-rejected.s"
    for old, new, reason in (
        ("GlobalReadVectorWidthA: 8", "GlobalReadVectorWidthA: 4", b"verified source A/B read widths"),
        ("GlobalReadVectorWidthB: 8", "GlobalReadVectorWidthB: 2", b"verified source A/B read widths"),
        ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 2", b"output width 1"),
        ("WorkGroupMapping: 1", "WorkGroupMapping: 2", b"FreeSize schedule"),
        ("SourceSwap: false", "SourceSwap: true", b"non-coalesced single-split"),
        ("BiasSrc: D", "BiasSrc: A", b"bias, scale and activation epilogue"),
    ):
        path.write_text(common.replace(old, new))
        run = subprocess.run([*emit, rejected, *abi], capture_output=True)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 full DepthU64 admitted {new!r}: {run.stderr!r}")
    path.write_text(common)
    run = subprocess.run([*emit, rejected, "--launch-abi", "standalone-v3-104"], capture_output=True)
    if run.returncode == 0 or rejected.exists() or b"requires --launch-abi standalone-v3" not in run.stderr:
        raise ValueError("gfx942 full DepthU64 accepted a compact launch packet")

    verify_gfx942_bbs_catalog(args, work, common, reference)
    verify_gfx942_typed_catalog(args, work, common, reference)
    verify_gfx942_typed_catalog(args, work, common, reference, source_swapped=True)
    verify_gfx942_typed_catalog(args, work, common, reference, b_reduction=True)
    verify_gfx942_typed_catalog(args, work, common, reference, b_reduction=True, source_swapped=True)
    verify_gfx942_typed_catalog(args, work, common, reference, b_reduction=True, source_swapped=True,
                                 scheduled_swap=True)
    verify_gfx942_typed_catalog(args, work, common, reference, b_reduction=True, a_free=False)
    verify_gfx942_kk_native_aliases(args, work, common, reference)
    verify_gfx942_kk_gridbased_aliases(args, work, common, reference)
    verify_gfx942_kn_source_swap(args, work, common, reference)
    verify_gfx942_fragmented_catalog(args, work, common, reference)
    verify_gfx942_16x192_am_bk_catalog(args, work, common, reference)
    verify_gfx942_grouped_single_split(args, work, reference)


def verify_gfx942_typed_catalog(args, work, full, reference, *, b_reduction=False,
                                 source_swapped=False, scheduled_swap=False, a_free=True):
    common = full.split("Solutions:", 1)[0]
    if a_free:
        common = common.replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
    rows = (
        ((16, 16), "f32", "k1-16x16-mfma16-a-m-b-n", (
            (32, 0, 6528, ("0uR2vq702kOO", "0uR2vq70CZS3", "0uR2vq6zhjKI", "0uR2vq6zrri3")),
            (64, 32, 12928, ("0uR2vq6yxxZ4", "0uR2vq6z0CF0", "0uR2vq6yT57m", "0uR2vq6yPVvK")),
            (128, 61, 25856, ("0uR2vq6xg6aV", "0uR2vq6y8VFR", "0uR2vq6xnj5i", "0uR2vq6xSjyk")),
        )),
        ((16, 16), "f16", "k1-16x16-mfma16-hhs-a-m-b-n", (
            (32, 0, 6528, ("0uR2vq5tGqLF", "0uR2vq5tFwgP", "0uR2vq5swAbP", "0uR2vq5sw7of")),
            (64, 32, 12928, ("0uR2vq5s2XKI", "0uR2vq5rEhzt", "0uR2vq5s2MFB", "0uR2vq5rSz6T")),
            (128, 61, 25856, ("0uR2vq5pTBz9", "0uR2vq5oz5jG", "0uR2vq5prYrM", "0uR2vq5oqzPR")),
        )),
        ((16, 64), "f32", "k1-16x64-mfma16-a-m-b-n", (
            (32, 12, 14464, ("0uR2vq6zlqOQ", "0uR2vq6zVVTJ",)),
            (64, 44, 28800, ("0uR2vq6yM5n0", "0uR2vq6zGvjd",)),
            (128, 71, 57600, ("0uR2vq6xazwO", "0uR2vq6xDyTX",)),
        )),
        ((16, 64), "f16", "k1-16x64-mfma16-hhs-a-m-b-n", (
            (32, 12, 14464, ("0uR2vq5t9ozo", "0uR2vq5sI7H4",)),
            (64, 44, 28800, ("0uR2vq5qQKqe", "0uR2vq5qAQHj",)),
            (128, 71, 57600, ("0uR2vq5pNVgj", "0uR2vq5oTpFt",)),
        )),
        ((32, 16), "f32", "k1-32x16-mfma16-a-m-b-n", (
            (32, 4, 7552, ("0uR2vq70O1zI", "0uR2vq70FRSw")),
            (64, 36, 15104, ("0uR2vq6z3rbH", "0uR2vq6zALyw")),
            (128, 65, 30208, ("0uR2vq6xb9uV", "0uR2vq6xhDtp")),
        )),
        ((32, 16), "f16", "k1-32x16-mfma16-hhs-a-m-b-n", (
            (32, 4, 7552, ("0uR2vq5t5Asb", "0uR2vq5sSoyk")),
            (64, 36, 15104, ("0uR2vq5qwxBs", "0uR2vq5pyzxh")),
            (128, 65, 30208, ("0uR2vq5oxaK4", "0uR2vq5pcD3I")),
        )),
        ((64, 16), "f32", "k1-64x16-mfma16-a-m-b-n", (
            (32, 6, 13824, ("0uR2vq70QJ30", "0uR2vq6zo7bl")),
            (64, 38, 27648, ("0uR2vq6zQnQc", "0uR2vq6zOcOs")),
            (128, 67, 55296, ("0uR2vq6xuU39", "0uR2vq6xMfia")),
        )),
        ((64, 16), "f16", "k1-64x16-mfma16-hhs-a-m-b-n", (
            (32, 6, 13824, ("0uR2vq5sc1Xt", "0uR2vq5t6K2O")),
            (64, 38, 27648, ("0uR2vq5qxloo", "0uR2vq5qvZr3")),
            (128, 67, 55296, ("0uR2vq5ph5LD", "0uR2vq5p8skl")),
        )),
        ((32, 32), "f32", "k1-32x32-mfma16-a-m-b-n", (
            (32, 8, 12928, ("0uR2vq6zlrOn",)),
            (64, 40, 25856, ("0uR2vq6zRdYd",)),
            (128, 69, 51712, ("0uR2vq6xmScQ",)),
        )),
        ((32, 32), "f16", "k1-32x32-mfma16-hhs-a-m-b-n", (
            (32, 8, 12928, ("0uR2vq5sDvcf",)),
            (64, 40, 25856, ("0uR2vq5qw04e",)),
            (128, 69, 51712, ("0uR2vq5p9Hh6",)),
        )),
    )
    suffix = "am-bk" if b_reduction else "am-bn"
    if b_reduction:
        common = common.replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
        rows = (
            ((16, 16), "f32", "k1-16x16-mfma16-a-m-b-k", (
                (32, 0, 6528, ('0uR2vqRWi7hX', '0uR2vqRWttMn')),
                (64, 33, 12928, ('0uR2vqRW06SU', '0uR2vqRW40yN')),
                (128, 66, 25856, ('0uR2vqRU9x4x', '0uR2vqRV7C8b')),
            )),
            ((16, 16), "f16", "k1-16x16-mfma16-hhs-a-m-b-k", (
                (32, 0, 6528, ('0uR2vqP4iTIY', '0uR2vqP4QXlz')),
                (64, 33, 12928, ('0uR2vqP22r5H', '0uR2vqP2xvQ6')),
                (128, 66, 25856, ('0uR2vqOzhgWp', '0uR2vqP02w0r')),
            )),
            ((32, 16), "f32", "k1-32x16-mfma16-a-m-b-k", (
                (32, 2, 7552, ('0uR2vqRXBriM',)),
                (64, 35, 15104, ('0uR2vqRVYnRY',)),
                (128, 68, 30208, ('0uR2vqRUaqkk',)),
            )),
            ((32, 16), "f16", "k1-32x16-mfma16-hhs-a-m-b-k", (
                (32, 2, 7552, ('0uR2vqP48aMg',)),
                (64, 35, 15104, ('0uR2vqP2iaq4',)),
                (128, 68, 30208, ('0uR2vqP0Jmbp',)),
            )),
            ((64, 16), "f32", "k1-64x16-mfma16-a-m-b-k", (
                (32, 3, 13824, ('0uR2vqRWeg0S',)),
                (64, 36, 27648, ('0uR2vqRVI2PW',)),
                (128, 69, 55296, ('0uR2vqRUof7q',)),
            )),
            ((64, 16), "f16", "k1-64x16-mfma16-hhs-a-m-b-k", (
                (32, 3, 13824, ('0uR2vqP4cVJB',)),
                (64, 36, 27648, ('0uR2vqP2JErX',)),
                (128, 69, 55296, ('0uR2vqP0FPBh',)),
            )),
            ((32, 32), "f32", "k1-32x32-mfma16-a-m-b-k", (
                (32, 4, 12928, ('0uR2vqRX4Do4',)),
                (64, 37, 25856, ('0uR2vqRW5brQ',)),
                (128, 70, 51712, ('0uR2vqRUAgob',)),
            )),
            ((32, 32), "f16", "k1-32x32-mfma16-hhs-a-m-b-k", (
                (32, 4, 12928, ('0uR2vqP5FGDt',)),
                (64, 37, 25856, ('0uR2vqP2uQSF',)),
                (128, 70, 51712, ('0uR2vqOzwHRO',)),
            )),
            ((16, 64), "f32", "k1-16x64-mfma16-a-m-b-k", (
                (32, 7, 14464, ('0uR2vqRXE2j5', '0uR2vqRWg2NJ')),
                (64, 40, 28800, ('0uR2vqRVyge9', '0uR2vqRVcSWy')),
                (128, 72, 57600, ('0uR2vqRUUe8r', '0uR2vqRUQr2U')),
            )),
            ((16, 64), "f16", "k1-16x64-mfma16-hhs-a-m-b-k", (
                (32, 7, 14464, ('0uR2vqP47Qxh', '0uR2vqP3OHTs')),
                (64, 40, 28800, ('0uR2vqP2JttO', '0uR2vqP0mEI6')),
                (128, 72, 57600, ('0uR2vqP0UUKc', '0uR2vqP0MsoF')),
            )),
        )
        b_k_widths = {
            (16, 16, 32): ((8, 4), (1, 4)),
            (16, 16, 64): ((8, 8), (1, 8)),
            (16, 16, 128): ((8, 8), (1, 8)),
            (32, 16, 32): ((8, 4),),
            (32, 16, 64): ((8, 8),),
            (32, 16, 128): ((8, 8),),
            (64, 16, 32): ((8, 2),),
            (64, 16, 64): ((8, 4),),
            (64, 16, 128): ((8, 8),),
            (32, 32, 32): ((4, 4),),
            (32, 32, 64): ((8, 8),),
            (32, 32, 128): ((8, 8),),
            (16, 64, 32): ((2, 4), (1, 4)),
            (16, 64, 64): ((4, 8), (1, 8)),
            (16, 64, 128): ((8, 8), (1, 8)),
        }
    if source_swapped and b_reduction:
        suffix = "am-bk-source-swap"
        common = common.replace("SourceSwap: false", "SourceSwap: true")
        rows = (
            ((16, 16), "f32", "k1-16x16-mfma16-a-m-b-k", ((32, 88, 6528, ("0uR2vqRSxy3E",)),)),
            ((32, 32), "f16", "k1-32x32-mfma16-hhs-a-m-b-k", (
                (128, 414, 51712, ("0uR2vqOdaJb8",)),
                (128, 586, 51712, ("0uR2vqOUsIOo",)),
            )),
            ((16, 64), "f16", "k1-16x64-mfma16-hhs-a-m-b-k", ((128, 1806, 57600, ("0uR2vqNcainu",)),)),
        )
        b_k_widths = {
            (16, 16, 32): ((1, 4),),
            (32, 32, 128): ((8, 8),),
            (16, 64, 128): ((1, 8),),
        }
    elif source_swapped:
        suffix = "am-bn-source-swap"
        common = common.replace("SourceSwap: false", "SourceSwap: true")
        rows = (
            ((16, 16), "f32", "k1-16x16-mfma16-a-m-b-n", (
                (32, 81, 6528, ("0uR2vq6xFItL", "0uR2vq6xtQRf", "0uR2vq6xL9yG", "0uR2vq6xdlmN")),
                (64, 259, 12928, ("0uR2vq6sdeD7", "0uR2vq6ryd6o", "0uR2vq6sUbKX", "0uR2vq6rnvAD")),
            )),
            ((16, 16), "f16", "k1-16x16-mfma16-hhs-a-m-b-n", (
                (32, 81, 6528, ("0uR2vq5nfhky", "0uR2vq5o8DRM", "0uR2vq5nx0EN", "0uR2vq5oMt55")),
                (64, 259, 12928, ("0uR2vq5eX8p9", "0uR2vq5dTP8M", "0uR2vq5cb40f", "0uR2vq5d6Gup")),
            )),
            ((32, 16), "f32", "k1-32x16-mfma16-a-m-b-n", (
                (32, 85, 7552, ("0uR2vq6y9S3G", "0uR2vq6xYpsW")),
                (64, 263, 15104, ("0uR2vq6rme9t", "0uR2vq6s3lNL")),
            )),
            ((32, 16), "f16", "k1-32x16-mfma16-hhs-a-m-b-n", (
                (32, 85, 7552, ("0uR2vq5oVmqu", "0uR2vq5nxHRP")),
                (64, 263, 15104, ("0uR2vq5cdNc4", "0uR2vq5d6WCq")),
            )),
            ((64, 16), "f32", "k1-64x16-mfma16-a-m-b-n", (
                (32, 87, 13824, ("0uR2vq6xpTfm", "0uR2vq6y0dRw")),
                (64, 265, 27648, ("0uR2vq6rjLrW", "0uR2vq6rm5dU")),
            )),
            ((64, 16), "f16", "k1-64x16-mfma16-hhs-a-m-b-n", (
                (32, 87, 13824, ("0uR2vq5nx30b", "0uR2vq5ngzW8")),
                (64, 265, 27648, ("0uR2vq5dBtzL", "0uR2vq5ckJbb")),
            )),
            ((16, 64), "f32", "k1-16x64-mfma16-a-m-b-n", (
                (32, 109, 14464, ("0uR2vq6wItJL", "0uR2vq6wtJrx")),
                (64, 287, 28800, ("0uR2vq6qUiRF", "0uR2vq6qXPBb")),
            )),
            ((16, 64), "f16", "k1-16x64-mfma16-hhs-a-m-b-n", (
                (32, 109, 14464, ("0uR2vq5mMv3G", "0uR2vq5m9a4p")),
                (64, 287, 28800, ("0uR2vq5cDX27", "0uR2vq5bx8Sb")),
            )),
            ((32, 32), "f32", "k1-32x32-mfma16-a-m-b-n", (
                (32, 95, 12928, ("0uR2vq6w9kMP",)),
                (64, 273, 25856, ("0uR2vq6r368f",)),
                (128, 414, 51712, ("0uR2vq6o3aaS",)),
            )),
            ((32, 32), "f16", "k1-32x32-mfma16-hhs-a-m-b-n", (
                (32, 95, 12928, ("0uR2vq5nGcPN",)),
                (64, 273, 25856, ("0uR2vq5cJzWE",)),
                (128, 414, 51712, ("0uR2vq5Uv6vm",)),
            )),
        )
    if scheduled_swap:
        suffix = "am-bk-source-swap-wgm8"
        common = common.replace("WorkGroupMapping: 1", "WorkGroupMapping: 8").replace(
            "StaggerU: 0", "StaggerU: 8").replace("StaggerUStride: 0", "StaggerUStride: 256")
        rows = (
            ((32, 16), "f16", "k1-32x16-mfma16-hhs-a-m-b-k", ((128, 1866, 30208, ("0uR2vqNbCWOQ",)),)),
            ((16, 16), "f16", "k1-16x16-mfma16-hhs-a-m-b-k", ((128, 1873, 25856, ("0uR2vqNaxMcN",)),)),
            ((32, 32), "f16", "k1-32x32-mfma16-hhs-a-m-b-k", ((128, 1879, 51712, ("0uR2vqNaC1EC",)),)),
        )
        b_k_widths = {(32, 16, 128): ((8, 8),), (16, 16, 128): ((8, 8),), (32, 32, 128): ((8, 8),)}
    if not a_free:
        suffix = "kk"
        rows = (
            ((16, 16), "f32", "k1-16x16-mfma16-k-k", (
                (32, 0, 6528, ("0uR2vqyDO6OU",)),
                (64, 26, 12928, ("0uR2vqyCDYCN",)),
                (128, 52, 25856, ("0uR2vqyAo33b",)),
            )),
            ((16, 16), "f16", "k1-16x16-mfma16-hhs-k-k", (
                (32, 0, 6528, ("0uR2vqwf8v4V",)),
                (64, 26, 12928, ("0uR2vqwcx2wW",)),
                (128, 52, 25856, ("0uR2vqwa5UNC",)),
            )),
            ((32, 16), "f32", "k1-32x16-mfma16-k-k", (
                (32, 1, 7552, ("0uR2vqyDP6i3",)),
                (64, 27, 15104, ("0uR2vqyCad6U",)),
                (128, 53, 30208, ("0uR2vqyAiUHu",)),
            )),
            ((32, 16), "f16", "k1-32x16-mfma16-hhs-k-k", (
                (32, 1, 7552, ("0uR2vqwec85g",)),
                (64, 27, 15104, ("0uR2vqwdJRpw",)),
                (128, 53, 30208, ("0uR2vqwaMgf3",)),
            )),
            ((64, 16), "f32", "k1-64x16-mfma16-k-k", (
                (32, 2, 13824, ("0uR2vqyDb0ia",)),
                (64, 28, 27648, ("0uR2vqyCq8Ko",)),
                (128, 54, 55296, ("0uR2vqyBWamB",)),
            )),
            ((64, 16), "f16", "k1-64x16-mfma16-hhs-k-k", (
                (32, 2, 13824, ("0uR2vqwfF5vU",)),
                (64, 28, 27648, ("0uR2vqwcvpL8",)),
                (128, 54, 55296, ("0uR2vqwaS5Cy",)),
            )),
            ((32, 32), "f32", "k1-32x32-mfma16-k-k", (
                (32, 3, 12928, ("0uR2vqyDzx6w",)),
                (64, 29, 25856, ("0uR2vqyBwi89",)),
                (128, 55, 51712, ("0uR2vqyB0op0",)),
            )),
            ((32, 32), "f16", "k1-32x32-mfma16-hhs-k-k", (
                (32, 3, 12928, ("0uR2vqwfNeij",)),
                (64, 29, 25856, ("0uR2vqwdFL0W",)),
                (128, 55, 51712, ("0uR2vqwaWpx7",)),
            )),
            ((16, 64), "f32", "k1-16x64-mfma16-k-k", (
                (32, 6, 14464, ("0uR2vqyDTYIa",)),
                (64, 32, 28800, ("0uR2vqyCiBoq",)),
                (128, 57, 57600, ("0uR2vqyAiFI9",)),
            )),
            ((16, 64), "f16", "k1-16x64-mfma16-hhs-k-k", (
                (32, 6, 14464, ("0uR2vqwfKNjH",)),
                (64, 32, 28800, ("0uR2vqwcfMiJ",)),
                (128, 57, 57600, ("0uR2vqwa6Skd",)),
            )),
        )
        b_k_widths = {
            (16, 16, 32): ((4, 4),),
            (16, 16, 64): ((8, 8),),
            (16, 16, 128): ((8, 8),),
            (32, 16, 32): ((4, 4),),
            (32, 16, 64): ((8, 8),),
            (32, 16, 128): ((8, 8),),
            (64, 16, 32): ((4, 2),),
            (64, 16, 64): ((8, 4),),
            (64, 16, 128): ((8, 8),),
            (32, 32, 32): ((4, 4),),
            (32, 32, 64): ((8, 8),),
            (32, 32, 128): ((8, 8),),
            (16, 64, 32): ((2, 4),),
            (16, 64, 64): ((4, 8),),
            (16, 64, 128): ((8, 8),),
        }
    path = work / f"gfx942-k1-{suffix}.yaml"
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    abi = ["--launch-abi", "standalone-v3"]
    reject = work / f"gfx942-k1-{suffix}-rejected.s"
    for (m, n), cd, config, cohorts in rows:
        threads = m * n // 4
        typed = common if cd == "f32" else common.replace("DestDataType: 0", "DestDataType: 4").replace(
            "BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
        expected = {
            **reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads)},
            "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                     for field in reference["args"]],
        }
        for depth, first_index, lds, uids in cohorts:
            if b_reduction:
                widths = b_k_widths[m, n, depth]
            elif n == 64:
                widths = ((depth // 16, 8), (1, 8))
            elif n == 32:
                width = 4 if depth == 32 else 8
                widths = ((width, width),)
            elif m == 16:
                widths = ((8, 8), (1, 8), (8, 1), (1, 1))
            else:
                read_b = min(8, depth // (m // 4))
                widths = ((8, read_b), (8, 1))
            for index, (uid, (read_a, read_b)) in enumerate(zip(uids, widths, strict=True), start=first_index):
                fixture = typed.replace("DepthU: 64", f"DepthU: {depth}") + f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: [{m}, {threads // m}, 1]
  NumThreads: {threads}
  MIWaveGroup: [{m // 16}, {n // 16}]
  GlobalReadVectorWidthA: {read_a}
  GlobalReadVectorWidthB: {read_b}
"""
                if source_swapped and not b_reduction:
                    fixture += """  ActivationFuncCall: true
  StoreVectorWidth: 1
  StoreRemapVectorWidth: 0
  1LDSBuffer: 0
"""
                if scheduled_swap or (source_swapped and index in (586, 1806)):
                    fixture += "  _GlobalAccumulation: MultipleBuffer\n"
                if scheduled_swap:
                    fixture += """  InternalSupportParams:
    SupportCustomWGM: true
    SupportUserGSU: true
"""
                path.write_text(fixture)
                row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
                if (row.get("status"), row.get("configuration"), row.get("cd_format"), row.get("a_contiguous_axis"),
                        row.get("b_contiguous_axis"), row.get("depth_u"), row.get("workgroup_size")) != (
                        "accepted", config, cd, "M" if a_free else "K", "K" if b_reduction else "N", depth, threads):
                    raise ValueError(f"gfx942 {suffix} row {index} selected the wrong contract: {row!r}")
                selected, named = (work / f"gfx942-k1-{suffix}-{cd}-{index}-{kind}.s" for kind in ("catalog", "named"))
                index_option = ["--solution-index", str(index)]
                subprocess.run([*emit, selected, *abi, *index_option], check=True)
                depth_option = ["--depth-u", str(depth)] if depth != 32 else []
                subprocess.run([args.program, "--emit-config", config, "--target", "gfx942", "--output", named,
                                *depth_option], check=True)
                verify_cdna_pair(args, selected, named, expected, 144, lds, target="gfx942")
        if source_swapped and not b_reduction:
            failures = (
                ("StoreVectorWidth: 1", "StoreVectorWidth: 4"),
                ("StoreRemapVectorWidth: 0", "StoreRemapVectorWidth: 4"),
                ("1LDSBuffer: 0", "1LDSBuffer: 1"),
                ("ActivationFuncCall: true", "ActivationFuncCall: false"),
                (f"GlobalReadVectorWidthA: {read_a}", "GlobalReadVectorWidthA: 4"),
                (f"DestDataType: {0 if cd == 'f32' else 4}", f"DestDataType: {4 if cd == 'f32' else 0}"),
                (f"SolutionIndex: {index}", f"SolutionIndex: {index - 1}"),
            )
            for before, after in failures:
                path.write_text(fixture.replace(before, after))
                failure = subprocess.run([*emit, reject, *abi], capture_output=True)
                if failure.returncode == 0 or reject.exists():
                    raise ValueError(f"gfx942 {suffix} admitted {after}")
            path.write_text(fixture)
            failure = subprocess.run([*emit, reject, "--launch-abi", "standalone-v3-104", *index_option],
                                     capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError(f"gfx942 {suffix} admitted the compact launch packet")
        if b_reduction:
            failure = subprocess.run([args.program, "--emit-config", config, "--target", "gfx942",
                                      "--output", reject, "--depth-u", "256"], capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError(f"gfx942 {suffix} admitted unverified DepthU256")
        if not a_free:
            path.write_text(fixture.replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]"))
            failure = subprocess.run([*emit, reject, *abi, *index_option], capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError("gfx942 K/K catalog admitted a changed A layout")
            failure = subprocess.run([args.program, "--emit-config", config, "--target", "gfx942",
                                      "--output", reject, "--operand-layout", "a-free-b-k"], capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError("gfx942 named K/K profile admitted a changed A layout")
        if scheduled_swap:
            for changed in (
                fixture.replace("WorkGroupMapping: 8", "WorkGroupMapping: 1"),
                fixture.replace("StaggerU: 8", "StaggerU: 0"),
                fixture.replace("StaggerUStride: 256", "StaggerUStride: 512"),
                fixture + "    UseUniversalArgs: false\n",
                fixture + "    SupportCustomStaggerU: false\n",
                fixture + "    KernArgsVersion: 2\n",
            ):
                path.write_text(changed)
                failure = subprocess.run([*emit, reject, *abi, *index_option], capture_output=True)
                if failure.returncode == 0 or reject.exists():
                    raise ValueError(f"gfx942 {suffix} admitted changed schedule or host support")
        if scheduled_swap or (source_swapped and index in (586, 1806)):
            path.write_text(fixture.replace("_GlobalAccumulation: MultipleBuffer", "_GlobalAccumulation: null"))
            failure = subprocess.run([*emit, reject, *abi, *index_option], capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError(f"gfx942 {suffix} admitted a different accumulation contract")
        for before, after in (
            (f"SolutionUID: {uid}", "SolutionUID: unsupported"),
            (f"DepthU: {depth}", f"DepthU: {64 if depth == 128 else 128}"),
            (f"DepthU: {depth}", "DepthU: 256"),
            (f"MacroTile0: {m}", "MacroTile0: 128"),
            ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"),
            ("GlobalSplitU: 1", "GlobalSplitU: 2"),
            (f"GlobalReadVectorWidthB: {read_b}", "GlobalReadVectorWidthB: 16"),
            ("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]") if b_reduction
                else ("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]"),
            ("SourceSwap: true", "SourceSwap: false") if source_swapped
                else ("SourceSwap: false", "SourceSwap: true"),
        ):
            path.write_text(fixture.replace(before, after))
            failure = subprocess.run([*emit, reject, *abi, *index_option], capture_output=True)
            if failure.returncode == 0 or reject.exists():
                raise ValueError(f"gfx942 {suffix} catalog admitted {after}")


def verify_gfx942_16x32_guards(args, path, fixture, emit, rejected, configuration, index):
    abi = ("--launch-abi", "standalone-v3", "--solution-index", str(index))
    for before, after in (("MacroTile1: 32", "MacroTile1: 64"),
                          ("WorkGroup: [16, 8, 1]", "WorkGroup: [32, 4, 1]"),
                          ("StoreVectorWidth: 1", "StoreVectorWidth: 2"),
                          ("DepthU: 128", "DepthU: 64")):
        path.write_text(fixture.replace(before, after))
        failure = subprocess.run([*emit, rejected, *abi], capture_output=True)
        if failure.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 16x32 row {index} admitted {after!r}")
    path.write_text(fixture)
    for bad_abi in ("standalone-v3-104", "universal-v2"):
        failure = subprocess.run([*emit, rejected, "--launch-abi", bad_abi, "--solution-index", str(index)],
                                 capture_output=True)
        if failure.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 16x32 row {index} admitted {bad_abi}")
    failure = subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx942",
                              "--output", rejected, "--depth-u", "64"], capture_output=True)
    if failure.returncode == 0 or rejected.exists():
        raise ValueError(f"gfx942 16x32 request {configuration} admitted DepthU 64")


def verify_gfx942_kk_native_aliases(args, work, full, reference):
    common = full.split("Solutions:", 1)[0].replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
    path = work / "gfx942-k1-kk-alias.yaml"
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    cases = (
        (69, "0uR2vqyBRPRe", 16, 16, 32, "f32", 4, 4, True, "null", False, 0, 0, 6528, 1),
        (69, "0uR2vqwZrtZU", 16, 16, 32, "f16", 4, 4, True, "null", False, 0, 0, 6528, 1),
        (453, "0uR2vqw54gvp", 64, 16, 128, "f16", 8, 8, True, "MultipleBuffer", True, 4, 0, 55296, 1),
        (2398, "0uR2vquMqi4f", 16, 16, 64, "f16", 8, 8, True, "MultipleBuffer", True, 0, 0, 12928, 1),
        (1626, "0uR2vqusjet4", 16, 64, 128, "f16", 8, 2, True, "MultipleBuffer", True, 0, 4, 57600, 1),
        (2402, "0uR2vquMuJoP", 32, 16, 128, "f16", 8, 8, False, "MultipleBuffer", True, 0, 0, 30208, 1),
        (2083, "0uR2vquY0TjY", 16, 32, 128, "f16", 8, 8, True, "MultipleBuffer", False, 0, 0, 30976, 8),
        (2084, "0uR2vquXzjYw", 16, 64, 128, "f16", 8, 8, True, "MultipleBuffer", False, 0, 0, 57600, 8),
        (2182, "0uR2vquTa248", 32, 32, 128, "f16", 8, 8, True, "MultipleBuffer", False, 0, 0, 51712, 8),
        (2266, "0uR2vquS5kJg", 32, 16, 128, "f16", 8, 8, True, "MultipleBuffer", False, 0, 0, 30208, 8),
    )
    for index, uid, m, n, depth, cd, read_a, read_b, swapped, accumulation, arch_vgpr, nt_a, nt_b, lds, mapping in cases:
        threads = m * n // 4
        suffix = "-hhs" if cd == "f16" else ""
        configuration = f"k1-{m}x{n}-mfma16{suffix}-k-k"
        header = common.replace("DepthU: 64", f"DepthU: {depth}")
        if cd == "f16":
            header = header.replace("DestDataType: 0", "DestDataType: 4").replace(
                "BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
        fields = f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: [{m}, {threads // m}, 1]
  NumThreads: {threads}
  MIWaveGroup: [{m // 16}, {n // 16}]
  GlobalReadVectorWidthA: {read_a}
  GlobalReadVectorWidthB: {read_b}
  WorkGroupMapping: {mapping}
  SourceSwap: {str(swapped).lower()}
  MIArchVgpr: {str(arch_vgpr).lower()}
  NonTemporalA: {nt_a}
  NonTemporalB: {nt_b}
  ActivationFused: true
  ActivationFuncCall: true
  _GlobalAccumulation: {accumulation}
"""
        if (m, n) == (16, 32):
            fields += "  StoreVectorWidth: 1\n"
        if mapping == 8:
            fields += """  InternalSupportParams:
    SupportCustomStaggerU: true
    SupportCustomWGM: true
    SupportUserGSU: true
    UseUniversalArgs: true
"""
        path.write_text(header + fields)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        if (row.get("status"), row.get("configuration"), row.get("cd_format"), row.get("a_contiguous_axis"),
                row.get("b_contiguous_axis"), row.get("depth_u"), row.get("workgroup_size")) != (
                "accepted", configuration, cd, "K", "K", depth, threads):
            raise ValueError(f"gfx942 K/K alias {index} selected the wrong contract: {row!r}")
        selected, named, refused = (work / f"gfx942-kk-alias-{cd}-{index}-{kind}.s"
                                    for kind in ("catalog", "named", "refused"))
        abi = ["--launch-abi", "standalone-v3", "--solution-index", str(index)]
        subprocess.run([*emit, selected, *abi], check=True)
        depth_option = ["--depth-u", str(depth)] if depth != 32 else []
        subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx942", "--output", named,
                        *depth_option], check=True)
        expected = {
            **reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads)},
            "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                     for field in reference["args"]],
        }
        verify_cdna_pair(args, selected, named, expected, 144, lds, target="gfx942")
        mutations = (
            (f"  SolutionUID: {uid}", "  SolutionUID: unsupported"),
            (f"  SourceSwap: {str(swapped).lower()}", f"  SourceSwap: {str(not swapped).lower()}"),
            (f"  MIArchVgpr: {str(arch_vgpr).lower()}", f"  MIArchVgpr: {str(not arch_vgpr).lower()}"),
            (f"  NonTemporalA: {nt_a}", f"  NonTemporalA: {4 - nt_a}"),
            (f"  NonTemporalB: {nt_b}", f"  NonTemporalB: {4 - nt_b}"),
            ("  ActivationFused: true", "  ActivationFused: false"),
            ("  ActivationFuncCall: true", "  ActivationFuncCall: false"),
            (f"  _GlobalAccumulation: {accumulation}",
             "  _GlobalAccumulation: null" if accumulation == "MultipleBuffer"
             else "  _GlobalAccumulation: MultipleBuffer"),
        )
        if mapping == 8:
            mutations += (
                ("  WorkGroupMapping: 8", "  WorkGroupMapping: 1"),
                ("  SourceSwap: true", "  SourceSwap: true\n  StaggerU: 8"),
                ("  SourceSwap: true", "  SourceSwap: true\n  StaggerUStride: 256"),
                ("    SupportCustomStaggerU: true", "    SupportCustomStaggerU: false"),
                ("    SupportCustomWGM: true", "    SupportCustomWGM: false"),
                ("    SupportUserGSU: true", "    SupportUserGSU: false"),
                ("    UseUniversalArgs: true", "    UseUniversalArgs: false"),
                ("    UseUniversalArgs: true", "    UseUniversalArgs: true\n    KernArgsVersion: 2"),
            )
        if (m, n) == (16, 32):
            verify_gfx942_16x32_guards(args, path, header + fields, emit, refused, configuration, index)
        for before, after in mutations:
            path.write_text(header + fields.replace(before, after))
            failure = subprocess.run([*emit, refused, *abi], capture_output=True)
            if failure.returncode == 0 or refused.exists():
                raise ValueError(f"gfx942 K/K alias {index} admitted {after.strip()}")


def verify_gfx942_kk_gridbased_aliases(args, work, full, reference):
    defaults = (full.split("Solutions:", 1)[0].replace("LibraryType: FreeSize", "LibraryType: GridBased")
                .replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
                .replace("DepthU: 64", "DepthU: 32").replace("WorkGroupMappingXCC: 1", "WorkGroupMappingXCC: 8")
                .replace("GlobalReadVectorWidthA: 8", "GlobalReadVectorWidthA: 4")
                .replace("GlobalReadVectorWidthB: 8", "GlobalReadVectorWidthB: 4"))
    path = work / "gfx942-k1-kk-gridbased.yaml"
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    abi = ["--launch-abi", "standalone-v3", "--solution-index", "0"]
    for cd, uid, suffix in (("f32", "0uR2wA8ZhsB9", ""), ("f16", "0uR2w9zQbxV3", "-hhs")):
        header = defaults if cd == "f32" else defaults.replace("DestDataType: 0", "DestDataType: 4").replace(
            "BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
        fixture = header + f"""Solutions:
- SolutionIndex: 0
  SolutionUID: {uid}
  MacroTile0: 16
  MacroTile1: 16
  WorkGroup: [16, 4, 1]
  NumThreads: 64
  MIWaveGroup: [1, 1]
  StoreVectorWidth: 4
  ActivationFuncCall: true
"""
        configuration = f"k1-16x16-mfma16{suffix}-k-k"
        path.write_text(fixture)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        if (row.get("status"), row.get("configuration"), row.get("a_contiguous_axis"), row.get("b_contiguous_axis")) != (
                "accepted", configuration, "K", "K"):
            raise ValueError(f"gfx942 GridBased {cd} row 0 selected the wrong contract: {row!r}")
        selected, named, refused = (work / f"gfx942-kk-gridbased-{cd}-{kind}.s"
                                    for kind in ("catalog", "named", "refused"))
        subprocess.run([*emit, selected, *abi], check=True)
        subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx942", "--output", named],
                       check=True)
        metadata = {
            **reference,
            "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                     for field in reference["args"]],
        }
        verify_cdna_pair(args, selected, named, metadata, 144, 6528, target="gfx942")
        bad_abi = subprocess.run([*emit, refused, "--launch-abi", "standalone-v3-104"], capture_output=True)
        if bad_abi.returncode == 0 or refused.exists():
            raise ValueError("gfx942 GridBased K/K alias admitted the compact ABI")
        for before, after in ((uid, "unsupported"), ("LibraryType: GridBased", "LibraryType: FreeSize"),
                              ("WorkGroupMappingXCC: 8", "WorkGroupMappingXCC: 1"),
                              ("WorkGroupMappingXCCGroup: -1", "WorkGroupMappingXCCGroup: 304"),
                              ("StoreVectorWidth: 4", "StoreVectorWidth: 1"),
                              ("GlobalReadVectorWidthB: 4", "GlobalReadVectorWidthB: 8"),
                              ("GlobalSplitU: 1", "GlobalSplitU: 2"),
                              ("ActivationFuncCall: true", "ActivationFuncCall: false")):
            path.write_text(fixture.replace(before, after))
            failure = subprocess.run([*emit, refused, *abi], capture_output=True)
            if failure.returncode == 0 or refused.exists():
                raise ValueError(f"gfx942 GridBased K/K alias admitted {after!r}")


def verify_gfx942_fragmented_catalog(args, work, full, reference):
    base = (full.split("Solutions:", 1)[0].replace("DestDataType: 0", "DestDataType: 4")
            .replace("BetaOnlyUseBias: true", "BetaOnlyUseBias: false"))
    path = work / "gfx942-k1-fragmented-kn.yaml"
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    unswapped_sources = {
        "0uR2vqcAmw0p": (9, "0uR2vqcElFhY"),
        "0uR2vqc8OrGu": (13, "0uR2vqcFAz0J"),
        "0uR2vqc5uvS7": (21, "0uR2vqcEliWO"),
        "0uR2vqd6rKo0": (9, "0uR2vqd8VtPa"),
        "0uR2vqd5Sn6g": (13, "0uR2vqd8aPVD"),
        "0uR2vqwXsVjw": (5, "0uR2vqwei7We"),
        "0uR2vqwVnEld": (9, "0uR2vqwfQK1G"),
        "0uR2vqwW1tzq": (12, "0uR2vqwdabqW"),
        "0uR2vqwS56uG": (18, "0uR2vqwe5pAJ"),
        "0uR2vqwQDvl6": (24, "0uR2vqweJQEN"),
        "0uR2vqwI49FG": (38, "0uR2vqwbYw7u"),
        "0uR2vqyBMg3V": (5, "0uR2vqyDTXFC"),
        "0uR2vqy9nQom": (9, "0uR2vqyDFAHs"),
        "0uR2vqy8cxev": (12, "0uR2vqyDJjaN"),
        "0uR2vqy7XTav": (24, "0uR2vqyCT3vy"),
        "0uR2vqy4UQhf": (38, "0uR2vqyBtq8l"),
    }
    cases = (
        (515, "0uR2vqblQmDX", "f16", 64, 32, 64, 0, 0, 30208, 2, None, "kn", 8, True, 2),
        (517, "0uR2vqblQ7jT", "f16", 64, 32, 64, 4, 0, 30208, 2, None, "kn", 8, True, 2),
        (71, "0uR2vqVXSXUQ", "bf16", 64, 32, 64, 0, 0, 30208, 2, None, "kn", 8, True, 2),
        (73, "0uR2vqVXOtLP", "bf16", 64, 32, 64, 4, 0, 30208, 2, None, "kn", 8, True, 2),
        (1444, "0uR2vqb4ziYS", "f16", 16, 128, 64, 0, 0, 55424, 2, None, "kn", 8, True, 2),
        (1450, "0uR2vqb5jFvf", "f16", 16, 128, 64, 0, 0, 55424, 2, None, "kn", 8, True, 2),
        (1561, "0uR2vqb0Pi7P", "f16", 16, 128, 64, 0, 4, 55424, 2, None, "kn", 8, True, 2),
        (1658, "0uR2vqaz7zpm", "f16", 16, 128, 32, 0, 0, 27776, 2, None, "kn", 8, True, 2),
        (1000, "0uR2vqUrdPWg", "bf16", 16, 128, 64, 0, 0, 55424, 2, None, "kn", 8, True, 2),
        (1006, "0uR2vqUruoSX", "bf16", 16, 128, 64, 0, 0, 55424, 2, None, "kn", 8, True, 2),
        (1117, "0uR2vqUoA0Vy", "bf16", 16, 128, 64, 0, 4, 55424, 2, None, "kn", 8, True, 2),
        (1214, "0uR2vqUkQPhD", "bf16", 16, 128, 32, 0, 0, 27776, 2, None, "kn", 8, True, 2),
        (497, "0uR2vqbnAPfh", "f16", 64, 32, 128, 4, 0, 60416, 8, 1, "kn", 8, True, 2),
        (814, "0uR2vqbVO9nO", "f16", 64, 32, 128, 0, 0, 60416, 8, 0, "kn", 8, True, 2),
        (896, "0uR2vqbRafIY", "f16", 64, 32, 128, 0, 0, 60416, 8, 1, "kn", 8, True, 2),
        (751, "0uR2vqbYbv91", "f16", 32, 64, 128, 0, 0, 61952, 8, 1, "kn", 8, True, 2),
        (813, "0uR2vqbV9CjI", "f16", 32, 64, 128, 0, 0, 61952, 8, 0, "kn", 8, True, 2),
        (53, "0uR2vqVZBLQO", "bf16", 64, 32, 128, 4, 0, 60416, 8, 1, "kn", 8, True, 2),
        (370, "0uR2vqVI5UMb", "bf16", 64, 32, 128, 0, 0, 60416, 8, 0, "kn", 8, True, 2),
        (452, "0uR2vqVDwUcy", "bf16", 64, 32, 128, 0, 0, 60416, 8, 1, "kn", 8, True, 2),
        (307, "0uR2vqVL86uZ", "bf16", 32, 64, 128, 0, 0, 61952, 8, 1, "kn", 8, True, 2),
        (369, "0uR2vqVI6Fi6", "bf16", 32, 64, 128, 0, 0, 61952, 8, 0, "kn", 8, True, 2),
        (125, "0uR2vqc8bWmB", "f16", 16, 128, 32, 0, 0, 27776, 2, 0, "kn", 8, False, 2),
        (295, "0uR2vqby2OuY", "f16", 16, 128, 64, 0, 0, 55424, 4, 1, "kn", 8, False, 2),
        (125, "0uR2vqd55edw", "f32", 16, 128, 32, 0, 0, 27776, 2, 0, "kn", 8, False, 2),
        (295, "0uR2vqczaf7l", "f32", 16, 128, 64, 0, 0, 55424, 4, 1, "kn", 8, False, 2),
        (119, "0uR2vqwW1tzq", "f16", 16, 128, 32, 0, 0, 27776, 2, 0, "kk", 4, False, 2),
        (281, "0uR2vqwI49FG", "f16", 16, 128, 64, 0, 0, 55424, 4, 1, "kk", 8, False, 2),
        (119, "0uR2vqy8cxev", "f32", 16, 128, 32, 0, 0, 27776, 2, 0, "kk", 4, False, 2),
        (281, "0uR2vqy4UQhf", "f32", 16, 128, 64, 0, 0, 55424, 4, 1, "kk", 8, False, 2),
        (803, "0uR2vqvfaYm9", "f16", 64, 32, 128, 0, 0, 60416, 8, 0, "kk", 8, True, 2),
        (359, "0uR2vqiBcpXf", "bf16", 64, 32, 128, 0, 0, 60416, 8, 0, "kk", 8, True, 2),
        (1548, "0uR2vqb2447H", "f16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1562, "0uR2vqb1MSFN", "f16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1665, "0uR2vqayY3Pu", "f16", 16, 256, 32, 0, 0, 54400, 2, 1, "kn", 8, True, 4),
        (1666, "0uR2vqayXjbj", "f16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1673, "0uR2vqaxnsTR", "f16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1104, "0uR2vqUngkDU", "bf16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1118, "0uR2vqUnbXoI", "bf16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1221, "0uR2vqUkjAoc", "bf16", 16, 256, 32, 0, 0, 54400, 2, 1, "kn", 8, True, 4),
        (1222, "0uR2vqUkLWB1", "bf16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (1229, "0uR2vqUkopBi", "bf16", 16, 256, 32, 0, 4, 54400, 2, 1, "kn", 8, True, 4),
        (190, "0uR2vqc3YQxI", "f16", 16, 256, 32, 0, 0, 54400, 2, 1, "kn", 8, False, 4),
        (190, "0uR2vqd2aOOJ", "f32", 16, 256, 32, 0, 0, 54400, 2, 1, "kn", 8, False, 4),
        (184, "0uR2vqwQDvl6", "f16", 16, 256, 32, 0, 0, 54400, 2, 1, "kk", 4, False, 4),
        (184, "0uR2vqy7XTav", "f32", 16, 256, 32, 0, 0, 54400, 2, 1, "kk", 4, False, 4),
        (186, "0uR2vqwQ3PNw", "f16", 48, 256, 32, 0, 0, 56576, 2, 1, "kk", 4, False, 4),
        (186, "0uR2vqy83a63", "f32", 48, 256, 32, 0, 0, 56576, 2, 1, "kk", 4, False, 4),
        (1226, "0uR2vqUkk9tx", "bf16", 48, 256, 32, 0, 0, 56576, 2, 1, "kn", 8, True, 4),
        (192, "0uR2vqc382Ld", "f16", 48, 256, 32, 0, 0, 56576, 2, 1, "kn", 8, False, 4),
        (1670, "0uR2vqax5xKx", "f16", 48, 256, 32, 0, 0, 56576, 2, 1, "kn", 8, True, 4),
        (192, "0uR2vqd3EgpU", "f32", 48, 256, 32, 0, 0, 56576, 2, 1, "kn", 8, False, 4),
        (152, "0uR2vqwS56uG", "f16", 16, 192, 32, 0, 0, 49280, 2, 0, "kk", 4, False, 3),
        (1007, "0uR2vqUrZtE8", "bf16", 16, 192, 32, 0, 0, 49280, 2, 1, "kn", 8, True, 3),
        (158, "0uR2vqc5uvS7", "f16", 16, 192, 32, 0, 0, 49280, 2, 0, "kn", 8, False, 3),
        (1451, "0uR2vqb5haNg", "f16", 16, 192, 32, 0, 0, 49280, 2, 1, "kn", 8, True, 3),
        (73, "0uR2vqwZuRdV", "f16", 192, 16, 32, 0, 0, 30720, 4, 0, "kk", 2, False, 1),
        (75, "0uR2vqcBmAqh", "f16", 192, 16, 32, 0, 0, 30720, 4, 0, "kn", 2, False, 1),
        (76, "0uR2vqcAlwSS", "f16", 192, 16, 32, 0, 0, 30720, 4, 0, "kn", 1, False, 1),
        (121, "0uR2vqwV8rB2", "f16", 48, 128, 32, 0, 0, 29952, 2, 0, "kk", 4, False, 2),
        (121, "0uR2vqy8ZmTM", "f32", 48, 128, 32, 0, 0, 29952, 2, 0, "kk", 4, False, 2),
        (1009, "0uR2vqUrXLdn", "bf16", 48, 128, 32, 0, 0, 29952, 2, 1, "kn", 8, True, 2),
        (127, "0uR2vqc8gBDw", "f16", 48, 128, 32, 0, 0, 29952, 2, 0, "kn", 8, False, 2),
        (1453, "0uR2vqb5p5b4", "f16", 48, 128, 32, 0, 0, 29952, 2, 1, "kn", 8, True, 2),
        (127, "0uR2vqd5IpDZ", "f32", 48, 128, 32, 0, 0, 29952, 2, 0, "kn", 8, False, 2),
        (109, "0uR2vqwVfGWl", "f16", 96, 96, 32, 0, 0, 30592, 4, 0, "kk", 4, False, 3),
        (115, "0uR2vqc841mo", "f16", 96, 96, 32, 0, 0, 30592, 4, 0, "kn", 4, False, 3),
        (239, "0uR2vqwM81Cz", "f16", 96, 32, 64, 0, 0, 50944, 8, 1, "kk", 8, False, 1),
        (72, "0uR2vqVXSMMr", "bf16", 96, 32, 64, 4, 0, 50944, 2, 1, "kn", 8, True, 1),
        (251, "0uR2vqc0gesP", "f16", 96, 32, 64, 0, 0, 50944, 8, 1, "kn", 8, False, 1),
        (516, "0uR2vqbl4mgU", "f16", 96, 32, 64, 4, 0, 50944, 2, 1, "kn", 8, True, 1),
        (107, "0uR2vqwVnEld", "f16", 32, 96, 32, 0, 0, 26240, 4, 0, "kk", 4, False, 3),
        (77, "0uR2vqwYv6Sp", "f16", 96, 32, 32, 0, 0, 25472, 4, 0, "kk", 4, False, 1),
        (113, "0uR2vqc8OrGu", "f16", 32, 96, 32, 0, 0, 26240, 4, 0, "kn", 4, False, 3),
        (81, "0uR2vqcAygi7", "f16", 96, 32, 32, 0, 0, 25472, 4, 0, "kn", 4, False, 1),
        (107, "0uR2vqy9nQom", "f32", 32, 96, 32, 0, 0, 26240, 4, 0, "kk", 4, False, 3),
        (77, "0uR2vqyBXXJP", "f32", 96, 32, 32, 0, 0, 25472, 4, 0, "kk", 4, False, 1),
        (113, "0uR2vqd5Sn6g", "f32", 32, 96, 32, 0, 0, 26240, 4, 0, "kn", 4, False, 3),
        (81, "0uR2vqd6lZ2k", "f32", 96, 32, 32, 0, 0, 25472, 4, 0, "kn", 4, False, 1),
        (251, "0uR2vqwKaAY1", "f16", 48, 64, 64, 0, 0, 49536, 4, 1, "kk", 8, False, 1),
        (83, "0uR2vqwXsVjw", "f16", 64, 48, 32, 0, 0, 16384, 4, 0, "kk", 2, False, 3),
        (89, "0uR2vqwXzt2V", "f16", 48, 64, 32, 0, 0, 24832, 2, 0, "kk", 4, False, 1),
        (265, "0uR2vqbzNU5e", "f16", 48, 64, 64, 0, 0, 49536, 4, 0, "kn", 8, False, 1),
        (89, "0uR2vqcAmw0p", "f16", 64, 48, 32, 0, 0, 16384, 4, 0, "kn", 2, False, 3),
        (95, "0uR2vqc9SzE9", "f16", 48, 64, 32, 0, 0, 24832, 2, 0, "kn", 8, False, 1),
        (251, "0uR2vqy5gxIf", "f32", 48, 64, 64, 0, 0, 49536, 4, 1, "kk", 8, False, 1),
        (83, "0uR2vqyBMg3V", "f32", 64, 48, 32, 0, 0, 16384, 4, 0, "kk", 2, False, 3),
        (89, "0uR2vqyA3Qp9", "f32", 48, 64, 32, 0, 0, 24832, 2, 0, "kk", 4, False, 1),
        (265, "0uR2vqd0Azeb", "f32", 48, 64, 64, 0, 0, 49536, 4, 0, "kn", 8, False, 1),
        (89, "0uR2vqd6rKo0", "f32", 64, 48, 32, 0, 0, 16384, 4, 0, "kn", 2, False, 3),
        (95, "0uR2vqd51u5Y", "f32", 48, 64, 32, 0, 0, 24832, 2, 0, "kn", 8, False, 1),
    )
    for (index, uid, precision, rows, columns, depth, non_temporal_a, non_temporal_b,
         lds, read_a, single_lds, axes, read_b, multiple_buffer, column_fragments) in cases:
        bf16 = precision == "bf16"
        header = (base.replace("DataType: 4", "DataType: 7").replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: [0, 7]")
                  if bf16 else base)
        if precision == "f32":
            header = header.replace("DestDataType: 4", "DestDataType: 0").replace(
                "BetaOnlyUseBias: false", "BetaOnlyUseBias: true")
        row_fragments = 3 if (rows, columns) in ((48, 64), (48, 128), (48, 256), (96, 32), (96, 96), (192, 16)) else 1
        wave_tile = f"[{row_fragments}, {column_fragments}]"
        b_axis = "K" if axes == "kk" else "N"
        b_indices = "[3, 1, 2]" if b_axis == "K" else "[1, 3, 2]"
        header = (header.replace("DepthU: 64", f"DepthU: {depth}")
                  .replace("GlobalReadVectorWidthA: 8", f"GlobalReadVectorWidthA: {read_a}")
                  .replace("GlobalReadVectorWidthB: 8", f"GlobalReadVectorWidthB: {read_b}")
                  .replace("IndexAssignmentsB: [1, 3, 2]", f"IndexAssignmentsB: {b_indices}")
                  .replace("MIWaveTile: [1, 1]", f"MIWaveTile: {wave_tile}"))
        accumulation = "MultipleBuffer" if multiple_buffer else "null"
        arch_vgpr = str(multiple_buffer).lower()
        workgroup_x = rows // row_fragments
        workgroup_y = 256 // workgroup_x
        wave_group = f"[{workgroup_x // 16}, {columns // (16 * column_fragments)}]"
        fixture = header + f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {rows}
  MacroTile1: {columns}
  WorkGroup: [{workgroup_x}, {workgroup_y}, 1]
  NumThreads: 256
  MIWaveGroup: {wave_group}
  SourceSwap: true
  MIArchVgpr: {arch_vgpr}
  NonTemporalA: {non_temporal_a}
  NonTemporalB: {non_temporal_b}
  StoreVectorWidth: 1
  ActivationFuncCall: true
  _GlobalAccumulation: {accumulation}
  InternalSupportParams:
    SupportCustomStaggerU: true
    SupportCustomWGM: true
    SupportUserGSU: true
    UseUniversalArgs: true
"""
        if single_lds is not None:
            fixture += f"  1LDSBuffer: {single_lds}\n"
        kind = "bbs" if bf16 else "hhs" if precision == "f16" else "hss"
        configuration = f"k1-{rows}x{columns}-mfma16-{kind}-k-{b_axis.lower()}-depth{depth}"
        path.write_text(fixture)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        if (row.get("status"), row.get("configuration"), row.get("a_contiguous_axis"), row.get("b_contiguous_axis"),
                row.get("workgroup_size"), row.get("depth_u")) != ("accepted", configuration, "K", b_axis, 256, depth):
            raise ValueError(f"gfx942 fragmented row {index} selected the wrong contract: {row!r}")
        selected, named, refused = (work / f"gfx942-fragmented-{kind}-{axes}-{index}-{arm}.s"
                                    for arm in ("catalog", "named", "refused"))
        abi = ["--launch-abi", "standalone-v3", "--solution-index", str(index)]
        subprocess.run([*emit, selected, *abi], check=True)
        request = [args.program, "--emit-config", configuration, "--target", "gfx942", "--output"]
        subprocess.run([*request, named], check=True)
        fields = ("A", "B", "C", "D") if bf16 else ("C", "D")
        expected = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"},
                    "args": [{**field, "value_type": precision} if field["name"] in fields else field
                             for field in reference["args"]]}
        verify_cdna_pair(args, selected, named, expected, 144, lds, target="gfx942", ab_type="bf16" if bf16 else "f16",
                         matrix_opcode=rb"v_mfma_f32_16x16x16_bf16 " if bf16 else None,
                         require_spill_free=max(row_fragments, column_fragments) >= 3)
        if uid in unswapped_sources:
            alias_index, alias_uid = unswapped_sources[uid]
            remap = 4 if precision == "f16" else 2
            alias_yaml = (fixture.replace(f"SolutionIndex: {index}\n", f"SolutionIndex: {alias_index}\n")
                          .replace(uid, alias_uid).replace("SourceSwap: true", "SourceSwap: false")
                          .replace("StoreVectorWidth: 1", f"StoreVectorWidth: 4\n  StoreRemapVectorWidth: {remap}"))
            path.write_text(alias_yaml)
            alias_out = work / f"gfx942-fragmented-unswapped-{kind}-{axes}-{alias_index}.s"
            alias = ["--solution-index", str(alias_index)]
            subprocess.run([*emit, alias_out, "--launch-abi", "standalone-v3", *alias], check=True)
            require_equal_bytes(selected.read_bytes(), alias_out.read_bytes(), alias_out)
            for before, after in (
                ("SourceSwap: false", "SourceSwap: true"),
                ("StoreVectorWidth: 4", "StoreVectorWidth: 1"),
                (f"StoreRemapVectorWidth: {remap}", "StoreRemapVectorWidth: 0"),
                ("NonTemporalA: 0", "NonTemporalA: 2"),
                ("ActivationFuncCall: true", "ActivationFuncCall: false"),
            ):
                path.write_text(alias_yaml.replace(before, after))
                failure = subprocess.run([*emit, refused, "--launch-abi", "standalone-v3", *alias], capture_output=True)
                if failure.returncode == 0 or refused.exists():
                    raise ValueError(f"gfx942 unswapped source alias admitted {after!r}")
            path.write_text(fixture)
        for bad_abi in ("standalone-v3-104", "universal-v2"):
            failed = subprocess.run([*emit, refused, "--launch-abi", bad_abi, *abi[2:]], capture_output=True)
            if failed.returncode == 0 or refused.exists():
                raise ValueError(f"gfx942 fragmented row {index} admitted {bad_abi}")
        different_depth = 32 if depth == 64 else 64
        mutations = ((uid, "unsupported"),
                              (f"WorkGroup: [{workgroup_x}, {workgroup_y}, 1]", f"WorkGroup: [{workgroup_x}, {2 * workgroup_y}, 1]"),
                              (f"MIWaveTile: {wave_tile}", "MIWaveTile: [1, 1]"),
                              (f"MIWaveGroup: {wave_group}", "MIWaveGroup: [1, 1]"), ("NumThreads: 256", "NumThreads: 512"),
                              ("WorkGroupMapping: 1", "WorkGroupMapping: 8"), ("WorkGroupMappingXCC: 1", "WorkGroupMappingXCC: 8"),
                              (f"DepthU: {depth}", f"DepthU: {different_depth}"),
                              ("StoreVectorWidth: 1", "StoreVectorWidth: 4"),
                              (f"NonTemporalA: {non_temporal_a}", "NonTemporalA: 2"),
                              (f"NonTemporalB: {non_temporal_b}", "NonTemporalB: 2"),
                              (f"GlobalReadVectorWidthA: {read_a}", "GlobalReadVectorWidthA: 1"),
                              (f"GlobalReadVectorWidthB: {read_b}", f"GlobalReadVectorWidthB: {2 if read_b == 1 else 1}"),
                              (f"MIArchVgpr: {arch_vgpr}", f"MIArchVgpr: {str(not multiple_buffer).lower()}"),
                              (f"_GlobalAccumulation: {accumulation}", "_GlobalAccumulation: SingleBuffer"))
        if single_lds is not None:
            mutations += ((f"1LDSBuffer: {single_lds}", f"1LDSBuffer: {1 - single_lds}"),)
        for before, after in mutations:
            path.write_text(fixture.replace(before, after))
            failed = subprocess.run([*emit, refused, *abi], capture_output=True)
            if failed.returncode == 0 or refused.exists():
                raise ValueError(f"gfx942 fragmented row {index} admitted {after!r}")
        denied = subprocess.run([*request, refused, "--depth-u", str(different_depth)], capture_output=True)
        if denied.returncode == 0 or refused.exists():
            raise ValueError(f"gfx942 fragmented name {configuration} admitted DepthU {different_depth}")


def verify_gfx942_16x192_am_bk_catalog(args, work, full, reference):
    header = (full.split("Solutions:", 1)[0].replace("DepthU: 64", "DepthU: 32")
              .replace("DestDataType: 0", "DestDataType: 4")
              .replace("BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
              .replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
              .replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
              .replace("MIWaveTile: [1, 1]", "MIWaveTile: [1, 3]")
              .replace("GlobalReadVectorWidthB: 8", "GlobalReadVectorWidthB: 4") + "Solutions:\n")
    rows = ((22, "0uR2vqP3u3wo", 2, "false", 4, 4), (23, "0uR2vqP3zkAE", 1, "false", 4, 4),
            (174, "0uR2vqOtDNJ1", 2, "true", 1, 0), (175, "0uR2vqOtnSDT", 1, "true", 1, 0))
    fixtures = {}
    for index, uid, read_a, swap, store, remap in rows:
        fixtures[index] = f"""- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: 16
  MacroTile1: 192
  WorkGroup: [16, 16, 1]
  NumThreads: 256
  MIWaveGroup: [1, 4]
  GlobalReadVectorWidthA: {read_a}
  SourceSwap: {swap}
  ActivationFuncCall: true
  StoreVectorWidth: {store}
  StoreRemapVectorWidth: {remap}
  1LDSBuffer: 0
"""
    path = work / "gfx942-16x192-am-bk.yaml"
    path.write_text(header + "".join(fixtures.values()))
    configuration = "k1-16x192-mfma16-hhs-a-m-b-k-depth32"
    report = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))
    named = work / "gfx942-16x192-am-bk-named.s"
    command = [args.program, "--emit-config", configuration, "--target", "gfx942", "--output"]
    subprocess.run([*command, named], check=True)
    emit = [args.program, "--emit-k1-yaml", path, "--output"]
    abi = ["--launch-abi", "standalone-v3"]
    for row, index in zip(report["solutions"], fixtures, strict=True):
        if (row.get("status"), row.get("solution_index"), row.get("configuration_index"), row.get("configuration"),
                row.get("depth_u"), row.get("a_contiguous_axis"), row.get("b_contiguous_axis"), row.get("cd_format")) != (
                "accepted", index, 214, configuration, 32, "M", "K", "f16"):
            raise ValueError(f"gfx942 16x192 A-M/B-K row {index} selected the wrong contract: {row!r}")
        selected = work / f"gfx942-16x192-am-bk-row{index}.s"
        subprocess.run([*emit, selected, *abi, "--solution-index", str(index)], check=True)
        require_equal_bytes(named.read_bytes(), selected.read_bytes(), selected)
    expected = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"},
                "args": [{**field, "value_type": "f16"} if field["name"] in ("C", "D") else field
                         for field in reference["args"]]}
    verify_cdna_pair(args, selected, named, expected, 144, 49280, target="gfx942", require_spill_free=True)

    def expect_rejection(argv):
        denied = subprocess.run(argv, capture_output=True)
        if denied.returncode == 0 or refused.exists():
            raise ValueError(f"gfx942 16x192 A-M/B-K accepted {argv!r}")

    refused = work / "gfx942-16x192-am-bk-refused.s"
    row22 = ["--solution-index", "22"]
    expect_rejection([*emit, refused, *row22])
    expect_rejection([*emit, refused, "--launch-abi", "standalone-v3-104", *row22])
    expect_rejection([args.program, "--emit-k0-yaml", path, "--output", refused, *row22])
    expect_rejection([*command, refused, "--depth-u", "64"])
    expect_rejection([*command, refused, "--cd-format", "f32"])
    fixture = header + fixtures[22]
    for before, after in (("DepthU: 32", "DepthU: 64"), ("DestDataType: 4", "DestDataType: 0"),
                          ("0uR2vqP3u3wo", "unproved"), ("SourceSwap: false", "SourceSwap: true"),
                          ("  GlobalReadVectorWidthA: 2", "  GlobalReadVectorWidthA: 1"),
                          ("StoreVectorWidth: 4", "StoreVectorWidth: 1"),
                          ("StoreRemapVectorWidth: 4", "StoreRemapVectorWidth: 0"),
                          ("1LDSBuffer: 0", "1LDSBuffer: 1")):
        path.write_text(fixture.replace(before, after))
        expect_rejection([*emit, refused, *abi, *row22])


def verify_gfx942_grouped_single_split(args, work, reference):
    expected = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"}}
    profiles = (("16x192", 32, 49280), ("192x16", 32, 30720), ("96x96", 32, 30592), ("96x32", 64, 50944))
    for tile, depth, lds in profiles:
        for axis_b in ("n", "k"):
            configuration = f"k1-{tile}-mfma16-hss-k-{axis_b}-depth{depth}-grouped-single-split"
            command = [args.program, "--emit-config", configuration, "--target", "gfx942", "--output"]
            first = work / f"{configuration}.s"
            repeated = work / f"{configuration}-repeat.s"
            for output in (first, repeated):
                subprocess.run([*command, output], check=True)
            verify_cdna_pair(args, first, repeated, expected, 144, lds, target="gfx942", require_spill_free=True)


def verify_gfx942_kn_source_swap(args, work, full, reference):
    base = full.split("Solutions:", 1)[0]
    path = work / "gfx942-k1-kn-source-swap.yaml"
    cases = (
        (72, "0uR2vqcBI0aD", 64, 16, 32, "f16", 4, 1, 13824, False, 0),
        (93, "0uR2vqcADY7D", 16, 64, 32, "f16", 2, 8, 14464, False, 0),
        (238, "0uR2vqc1D3d8", 16, 16, 64, "f16", 8, 1, 12928, False, 0),
        (240, "0uR2vqc1RlzA", 32, 16, 64, "f16", 8, 1, 15104, False, 0),
        (249, "0uR2vqc0R5qz", 32, 32, 64, "f16", 8, 8, 25856, False, 0),
        (391, "0uR2vqbsgTLC", 16, 16, 128, "f16", 8, 8, 25856, False, 0),
        (72, "0uR2vqd6Libg", 64, 16, 32, "f32", 4, 1, 13824, False, 0),
        (93, "0uR2vqd6HhA1", 16, 64, 32, "f32", 2, 8, 14464, False, 0),
        (238, "0uR2vqd19eN4", 16, 16, 64, "f32", 8, 1, 12928, False, 0),
        (240, "0uR2vqd0wlQO", 32, 16, 64, "f32", 8, 1, 15104, False, 0),
        (249, "0uR2vqd0Rtwx", 32, 32, 64, "f32", 8, 8, 25856, False, 0),
        (391, "0uR2vqcxqHGZ", 16, 16, 128, "f32", 8, 8, 25856, False, 0),
        (451, "0uR2vqbp6lvj", 32, 16, 128, "f16", 8, 1, 30208, True, 4),
        (452, "0uR2vqbpDuEQ", 32, 16, 128, "f16", 8, 1, 30208, True, 0),
        (455, "0uR2vqboUsOv", 64, 16, 128, "f16", 8, 1, 55296, True, 4),
        (464, "0uR2vqbntnsQ", 64, 16, 64, "f16", 2, 1, 27648, True, 4),
        (750, "0uR2vqbYVDeR", 32, 32, 128, "f16", 2, 8, 51712, True, 0),
    )
    for index, uid, m, n, depth, cd, read_a, read_b, lds, multiple_buffer, nt_a in cases:
        threads = m * n // 4
        configuration = "k1" if (m, n) == (16, 16) else f"k1-{m}x{n}-mfma16"
        header = base.replace("DepthU: 64", f"DepthU: {depth}")
        if cd == "f16":
            header = header.replace("DestDataType: 0", "DestDataType: 4").replace(
                "BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
        fields = f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: [{m}, {threads // m}, 1]
  NumThreads: {threads}
  MIWaveGroup: [{m // 16}, {n // 16}]
  GlobalReadVectorWidthA: {read_a}
  GlobalReadVectorWidthB: {read_b}
  SourceSwap: true
  MIArchVgpr: {str(multiple_buffer).lower()}
  NonTemporalA: {nt_a}
  NonTemporalB: 0
  ActivationFused: true
  ActivationFuncCall: true
"""
        if multiple_buffer:
            fields += "  _GlobalAccumulation: MultipleBuffer\n"
        path.write_text(header + fields)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        if (row.get("status"), row.get("configuration"), row.get("cd_format"), row.get("a_contiguous_axis"),
                row.get("b_contiguous_axis"), row.get("depth_u"), row.get("workgroup_size")) != (
                "accepted", configuration, cd, "K", "N", depth, threads):
            raise ValueError(f"gfx942 K/N source row {index} selected the wrong packet: {row!r}")
        selected, named, rejected = (work / f"gfx942-kn-swap-{cd}-{index}-{tag}.s"
                                     for tag in ("catalog", "named", "rejected"))
        emit = [args.program, "--emit-k1-yaml", path, "--output"]
        abi = ["--launch-abi", "standalone-v3", "--solution-index", str(index)]
        subprocess.run([*emit, selected, *abi], check=True)
        options = ["--depth-u", str(depth)] if depth != 32 else []
        if cd == "f16":
            options += ["--cd-format", cd]
        subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx942", "--output", named,
                        *options], check=True)
        expected = {
            **reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads)},
            "args": [{**field, "value_type": cd} if field["name"] in ("C", "D") else field
                     for field in reference["args"]],
        }
        verify_cdna_pair(args, selected, named, expected, 144, lds, target="gfx942")
        mutations = (
            (f"SolutionUID: {uid}", "SolutionUID: unsupported"),
            ("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]"),
            (f"  GlobalReadVectorWidthB: {read_b}", "  GlobalReadVectorWidthB: 16"),
            ("  SourceSwap: true", "  SourceSwap: false"),
            ("GlobalSplitU: 1", "GlobalSplitU: 2"),
            (f"  GlobalReadVectorWidthA: {read_a}", "  GlobalReadVectorWidthA: 16"),
            (f"  NonTemporalA: {nt_a}", f"  NonTemporalA: {4 - nt_a}"),
            (f"  MIArchVgpr: {str(multiple_buffer).lower()}", f"  MIArchVgpr: {str(not multiple_buffer).lower()}"),
            ("  NonTemporalB: 0", "  NonTemporalB: 4"),
        )
        if multiple_buffer:
            mutations += (
                ("  _GlobalAccumulation: MultipleBuffer\n", ""),
                ("  _GlobalAccumulation: MultipleBuffer", "  _GlobalAccumulation: MultipleBufferSingleKernel"),
            )
        else:
            mutations += (("  SourceSwap: true", "  SourceSwap: true\n  _GlobalAccumulation: MultipleBuffer"),)
        for before, after in mutations:
            path.write_text((header + fields).replace(before, after))
            failure = subprocess.run([*emit, rejected, *abi], capture_output=True)
            if failure.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 K/N row {index} admitted {after.strip()}")


def verify_gfx942_bbs_catalog(args, work, full, reference):
    fixture = (full.split("Solutions:", 1)[0].replace("DataType: 4", "DataType: 7")
               .replace("DestDataType: 0", "DestDataType: 7")
               .replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
               .replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: [0, 7]")
               .replace("BetaOnlyUseBias: true", "BetaOnlyUseBias: false")
               .replace("DepthU: 64", "DepthU: 128")
               .replace("GlobalSplitUAlgorithm: MultipleBuffer",
                        "GlobalSplitUAlgorithm: MultipleBuffer\n  _GlobalAccumulation: MultipleBuffer"))
    base = fixture
    fixture += """Solutions:
- SolutionIndex: 1958
  SolutionUID: 0uR2vqgsDkaF
  MacroTile0: 32
  MacroTile1: 16
  WorkGroup: [32, 4, 1]
  NumThreads: 128
  MIWaveGroup: [2, 1]
"""
    path = work / "gfx942-k1-bbs.yaml"
    path.write_text(fixture)
    configuration = "k1-32x16-mfma16-bbs"
    row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
    if (row["status"], row["configuration"], row["solution_index"], row["cd_format"], row["depth_u"],
            row["a_contiguous_axis"], row["b_contiguous_axis"], row["workgroup_size"], row["prefetch_global_read"]) != (
            "accepted", configuration, 1958, "bf16", 128, "K", "K", 128, 2):
        raise ValueError(f"gfx942 BBS K1 selected the wrong packet or configuration: {row!r}")
    source, named = (work / f"gfx942-k1-bbs-{output}.s" for output in ("catalog", "named"))
    emission = [args.program, "--emit-k1-yaml", path, "--output"]
    abi = ["--launch-abi", "standalone-v3", "--solution-index", "1958"]
    subprocess.run([*emission, source, *abi], check=True)
    request = [args.program, "--emit-config", configuration, "--target", "gfx942", "--output"]
    subprocess.run([*request, named], check=True)
    expected = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": "128"},
                "args": [{**field, "value_type": "bf16"} if field["name"] in ("A", "B", "C", "D") else field
                         for field in reference["args"]]}
    verify_cdna_pair(args, source, named, expected, 144, 30208, target="gfx942", ab_type="bf16",
                     matrix_opcode=rb"v_mfma_f32_16x16x16_bf16 ")

    rejected = work / "gfx942-k1-bbs-rejected.s"
    for before, after in (
        ("SolutionUID: 0uR2vqgsDkaF", "SolutionUID: wrong"),
        ("_GlobalAccumulation: MultipleBuffer", "_GlobalAccumulation: SingleBuffer"),
        ("GlobalSplitU: 1", "GlobalSplitU: 2"),
        ("DepthU: 128", "DepthU: 64"),
        ("BiasDataTypeList: [0, 7]", "BiasDataTypeList: [0, 4]"),
        ("GlobalReadVectorWidthB: 8", "GlobalReadVectorWidthB: 1"),
        ("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]"),
        ("SourceSwap: false", "SourceSwap: true"),
    ):
        path.write_text(fixture.replace(before, after))
        run = subprocess.run([*emission, rejected, *abi], capture_output=True)
        if run.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 BBS K1 catalog accepted {after}")
    for options in (("--cd-format", "f16"), ("--depth-u", "64"), ("--operand-layout", "a-free")):
        run = subprocess.run([*request, rejected, *options], capture_output=True)
        if run.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 BBS K1 request accepted {options!r}")

    verify_gfx942_bbs_native_aliases(args, work, base, reference)

def verify_gfx942_bbs_native_aliases(args, work, base, reference):
    path = work / "gfx942-k1-bbs-alias.yaml"
    cases = (
        (9, "0uR2vqiccVku", 64, 16, 128, 8, 8, 4, 0, 55296, 1, True),
        (21, "0uR2vqibBIRT", 64, 16, 64, 2, 2, 4, 0, 27648, 1, True),
        (1182, "0uR2vqhP7XOK", 16, 64, 128, 8, 2, 0, 4, 57600, 1, True),
        (1242, "0uR2vqhMOWG8", 16, 64, 64, 2, 8, 0, 0, 28800, 1, True),
        (1954, "0uR2vqgskxuK", 16, 16, 64, 8, 8, 0, 0, 12928, 1, True),
        (1955, "0uR2vqgsJz3J", 32, 16, 128, 8, 8, 0, 0, 30208, 1, True),
        (1957, "0uR2vqgsF7Ps", 32, 16, 64, 8, 4, 0, 0, 15104, 1, True),
        (1639, "0uR2vqh4PlK5", 16, 32, 128, 8, 8, 0, 0, 30976, 8, True),
        (1640, "0uR2vqh4IGXE", 16, 64, 128, 8, 8, 0, 0, 57600, 8, True),
        (1738, "0uR2vqh0ai96", 32, 32, 128, 8, 8, 0, 0, 51712, 8, True),
        (1822, "0uR2vqgwtPZl", 32, 16, 128, 8, 8, 0, 0, 30208, 8, True),
        (7, "0uR2vqVaSzjU", 32, 16, 128, 8, 1, 4, 0, 30208, 1, False),
        (8, "0uR2vqVbL8nW", 32, 16, 128, 8, 1, 0, 0, 30208, 1, False),
        (11, "0uR2vqVbOoJN", 64, 16, 128, 8, 1, 4, 0, 55296, 1, False),
        (20, "0uR2vqVaNzbJ", 64, 16, 64, 2, 1, 4, 0, 27648, 1, False),
        (306, "0uR2vqVKUMJP", 32, 32, 128, 2, 8, 0, 0, 51712, 1, False),
    )
    for index, uid, m, n, depth, read_a, read_b, nt_a, nt_b, lds, mapping, b_reduction in cases:
        threads = m * n // 4
        configuration = f"k1-{m}x{n}-mfma16-bbs" + ("" if b_reduction else "-k-n")
        configuration += "-depth64" if depth == 64 else ""
        header = base.replace("DepthU: 128", f"DepthU: {depth}")
        if not b_reduction:
            header = header.replace("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]")
        arch_vgpr = mapping == 1
        fields = f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: [{m}, {threads // m}, 1]
  NumThreads: {threads}
  MIWaveGroup: [{m // 16}, {n // 16}]
  GlobalReadVectorWidthA: {read_a}
  GlobalReadVectorWidthB: {read_b}
  SourceSwap: true
  MIArchVgpr: {str(arch_vgpr).lower()}
  WorkGroupMapping: {mapping}
  NonTemporalA: {nt_a}
  NonTemporalB: {nt_b}
  ActivationFused: true
  ActivationFuncCall: true
"""
        if (m, n) == (16, 32):
            fields += "  StoreVectorWidth: 1\n"
        if mapping == 8:
            fields += """  InternalSupportParams:
    SupportCustomStaggerU: true
    SupportCustomWGM: true
    SupportUserGSU: true
    UseUniversalArgs: true
"""
        path.write_text(header + fields)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        if (row.get("status"), row.get("configuration"), row.get("cd_format"), row.get("a_contiguous_axis"),
                row.get("b_contiguous_axis"), row.get("depth_u"), row.get("workgroup_size")) != (
                "accepted", configuration, "bf16", "K", "K" if b_reduction else "N", depth, threads):
            raise ValueError(f"gfx942 BBS source row {index} selected the wrong packet: {row!r}")
        source, named, rejected = (work / f"gfx942-bbs-alias-{index}-{tag}.s"
                                   for tag in ("catalog", "named", "rejected"))
        emit = [args.program, "--emit-k1-yaml", path, "--output"]
        abi = ["--launch-abi", "standalone-v3", "--solution-index", str(index)]
        subprocess.run([*emit, source, *abi], check=True)
        subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx942", "--output", named],
                       check=True)
        expected = {
            **reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads)},
            "args": [{**field, "value_type": "bf16"} if field["name"] in ("A", "B", "C", "D") else field
                     for field in reference["args"]],
        }
        verify_cdna_pair(args, source, named, expected, 144, lds, target="gfx942", ab_type="bf16",
                         matrix_opcode=rb"v_mfma_f32_16x16x16_bf16 ")
        mutations = (
            (f"SolutionUID: {uid}", "SolutionUID: unsupported"),
            ("DestDataType: 7", "DestDataType: 4"),
            ("BiasDataTypeList: [0, 7]", "BiasDataTypeList: [0, 4]"),
            ("GlobalSplitU: 1", "GlobalSplitU: 2"),
            ("_GlobalAccumulation: MultipleBuffer", "_GlobalAccumulation: null"),
            (("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]") if b_reduction
             else ("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")),
            (f"  NonTemporalA: {nt_a}", f"  NonTemporalA: {4 - nt_a}"),
            (f"  GlobalReadVectorWidthA: {read_a}", "  GlobalReadVectorWidthA: 16"),
            (f"  GlobalReadVectorWidthB: {read_b}", "  GlobalReadVectorWidthB: 16"),
            ("  SourceSwap: true", "  SourceSwap: false"),
            (f"  MIArchVgpr: {str(arch_vgpr).lower()}", f"  MIArchVgpr: {str(not arch_vgpr).lower()}"),
            (f"  NonTemporalB: {nt_b}", f"  NonTemporalB: {4 - nt_b}"),
        )
        if mapping == 8:
            mutations += (
                ("  WorkGroupMapping: 8", "  WorkGroupMapping: 1"),
                ("  SourceSwap: true", "  SourceSwap: true\n  StaggerU: 8"),
                ("  SourceSwap: true", "  SourceSwap: true\n  WorkGroupMappingXCC: 2"),
                ("    SupportCustomWGM: true", "    SupportCustomWGM: false"),
                ("    SupportCustomStaggerU: true", "    SupportCustomStaggerU: false"),
                ("    SupportUserGSU: true", "    SupportUserGSU: false"),
                ("    UseUniversalArgs: true", "    UseUniversalArgs: true\n    KernArgsVersion: 2"),
            )
        if (m, n) == (16, 32):
            verify_gfx942_16x32_guards(args, path, header + fields, emit, rejected, configuration, index)
        for before, after in mutations:
            path.write_text((header + fields).replace(before, after))
            failure = subprocess.run([*emit, rejected, *abi], capture_output=True)
            if failure.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 BBS row {index} admitted {after.strip()}")
        if not b_reduction:
            request = [args.program, "--emit-config", configuration, "--target", "gfx942", "--output", rejected]
            for options in (("--operand-layout", "b-k"), ("--cd-format", "f16"), ("--prefetch", "1")):
                failure = subprocess.run([*request, *options], capture_output=True)
                if failure.returncode == 0 or rejected.exists():
                    raise ValueError(f"gfx942 BBS K/N request accepted {options!r}")


def verify_gfx942_register128(args, work):
    target = ["--target", "gfx942"]
    emit = [args.program, "--emit-config", "k1", *target, "--output"]
    baseline = work / "gfx942-k1-scalar.s"
    subprocess.run([*emit, baseline], check=True)
    reference = metadata_contract(assemble(args, baseline, work / "gfx942-k1-scalar.o", target="gfx942"))
    if b"global_load_dwordx4" in baseline.read_bytes():
        raise ValueError("the gfx942 grouped default changed its scalar staging")

    def verify_prefetch_depths(profile, qualifiers, default_assembly, wide):
        assemblies = {default_assembly}
        for depth in (0, 1):
            first, second = (work / f"gfx942-k1-{profile}-pgr{depth}-{kind}.s" for kind in ("first", "repeat"))
            for path in (first, second):
                subprocess.run([*emit, path, "--prefetch", str(depth), *qualifiers], check=True)
            generated = verify_cdna_pair(args, first, second, reference, 144, 6528, target="gfx942")
            if ((b"global_load_dwordx4" in generated) != wide or b"global_load_ushort" not in generated or
                    generated in assemblies):
                raise ValueError(f"gfx942 grouped {profile} must use its own staging at prefetch {depth}")
            assemblies.add(generated)
        explicit = work / f"gfx942-k1-{profile}-pgr2-explicit.s"
        subprocess.run([*emit, explicit, "--prefetch", "2", *qualifiers], check=True)
        if explicit.read_bytes() != default_assembly:
            raise ValueError(f"gfx942 grouped {profile} explicit prefetch 2 changed default assembly")

    verify_prefetch_depths("scalar", (), baseline.read_bytes(), False)
    rejected = work / "gfx942-k1-register128-rejected.s"
    for profile, load_sites in (("register128", 6), ("register128-a", 3), ("register128-b", 3)):
        first, second = (work / f"gfx942-k1-{profile}-{kind}.s" for kind in ("first", "repeat"))
        for path in (first, second):
            subprocess.run([*emit, path, "--lds-copy", profile], check=True)
        wide = verify_cdna_pair(args, first, second, reference, 144, 6528, target="gfx942")
        if wide.count(b"global_load_dwordx4 ") != load_sites or b"global_load_ushort" not in wide:
            raise ValueError(f"gfx942 grouped {profile} requires the selected wide loads and a scalar fallback")
        verify_prefetch_depths(profile, ("--lds-copy", profile), wide, True)

        for name, processor, qualifiers in (
            ("k1", "gfx90a", ()), ("k1", "gfx950", ()), ("k1-32x16-mfma16", "gfx942", ()),
            ("k1-16x16-mfma16-compact", "gfx942", ()), ("k1", "gfx942", ("--operand-layout", "b-k")),
            ("k1", "gfx942", ("--cd-format", "f16")), ("k1", "gfx942", ("--depth-u", "64")),
        ):
            trial = subprocess.run([args.program, "--emit-config", name, "--target", processor, "--output", rejected,
                                    "--lds-copy", profile, *qualifiers], capture_output=True)
            if trial.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 grouped {profile} unexpectedly accepted {name}, {processor}, {qualifiers}")

    for depth in (0, 1):
        for qualifiers in (("--depth-u", "64"), ("--cd-format", "f16"), ("--operand-layout", "b-k"),
                           ("--bias-format", "bf16"), ("--lds-copy", "register128-ab")):
            run = subprocess.run([*emit, rejected, "--prefetch", str(depth), *qualifiers], capture_output=True)
            if run.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 grouped prefetch {depth} unexpectedly accepted {qualifiers}")


def verify_gfx90a_fixed_grouped_catalog(args, work):
    base = GFX90A_CATALOG.split("Solutions:", 1)[0].replace(
        "ArchitectureName: gfx90a", "ArchitectureName: gfx90a\nLibraryType: GridBased").replace(
        "GlobalSplitU: 1", """GlobalSplitU: 1
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  StaggerU: 0
  StaggerUStride: 0
  StaggerUMapping: 1""")
    reference = metadata_contract(assemble(args, args.reference, work / "gfx90a-fixed-grouped-reference.o"))
    path = work / "gfx90a-fixed-grouped.yaml"
    cases = (
        (13, "0uTnqGonbbFG", 32, "f32", True, "k1-16x64-mfma16-compact-k-k", "K", "K"),
        (138, "0uTnqGoqUaoC", 64, "f32", True, "k1-16x64-mfma16-compact-k-k-depth64", "K", "K"),
        (13, "0uTnqGnIVAy8", 32, "f16", True, "k1-16x64-mfma16-hhs-compact-k-k", "K", "K"),
        (138, "0uTnqGnKS5H3", 64, "f16", True, "k1-16x64-mfma16-hhs-compact-k-k-depth64", "K", "K"),
        (13, "0uTnqGlsyiwe", 32, "f16", False, "k1-16x64-mfma16-hhs-k-k", "K", "K"),
        (138, "0uTnqGlvdeKF", 64, "f16", False, "k1-16x64-mfma16-hhs-k-k-depth64", "K", "K"),
        (13, "0uTnqGnPWMkH", 32, "f32", False, "k1-16x64-mfma16-k-k", "K", "K"),
        (138, "0uTnqGnSJUGX", 64, "f32", False, "k1-16x64-mfma16-k-k-depth64", "K", "K"),
        (11, "0uTnqGhTXUXI", 32, "f16", True, "k1-16x64-mfma16-hhs-compact-a-m-b-k", "M", "K"),
        (93, "0uTnqGhVI0tb", 64, "f16", True, "k1-16x64-mfma16-hhs-compact-a-m-b-k-depth64", "M", "K"),
        (11, "0uTnqGitlXGM", 32, "f32", True, "k1-16x64-mfma16-compact-a-m-b-k", "M", "K"),
        (93, "0uTnqGiw3Pgh", 64, "f32", True, "k1-16x64-mfma16-compact-a-m-b-k-depth64", "M", "K"),
        (11, "0uTnqGg7Sz7E", 32, "f16", False, "k1-16x64-mfma16-hhs-a-m-b-k", "M", "K"),
        (93, "0uTnqGg9isuN", 64, "f16", False, "k1-16x64-mfma16-hhs-a-m-b-k-depth64", "M", "K"),
        (11, "0uTnqGhYuax3", 32, "f32", False, "k1-16x64-mfma16-a-m-b-k", "M", "K"),
        (93, "0uTnqGhawaYh", 64, "f32", False, "k1-16x64-mfma16-a-m-b-k-depth64", "M", "K"),
        (12, "0uTnqGbpRTtT", 32, "f16", True, "k1-16x64-mfma16-hhs-compact-a-m-b-n", "M", "N"),
        (95, "0uTnqGbsSyIr", 64, "f16", True, "k1-16x64-mfma16-hhs-compact-a-m-b-n-depth64", "M", "N"),
        (12, "0uTnqGdGwr6U", 32, "f32", True, "k1-16x64-mfma16-compact-a-m-b-n", "M", "N"),
        (95, "0uTnqGdH3XAx", 64, "f32", True, "k1-16x64-mfma16-compact-a-m-b-n-depth64", "M", "N"),
        (12, "0uTnqGaUp2AP", 32, "f16", False, "k1-16x64-mfma16-hhs-a-m-b-n", "M", "N"),
        (95, "0uTnqGaWBBXf", 64, "f16", False, "k1-16x64-mfma16-hhs-a-m-b-n-depth64", "M", "N"),
        (12, "0uTnqGbuu3Bl", 32, "f32", False, "k1-16x64-mfma16-a-m-b-n", "M", "N"),
        (95, "0uTnqGbxFc3y", 64, "f32", False, "k1-16x64-mfma16-a-m-b-n-depth64", "M", "N"),
    )
    cases = tuple((*case, (16, 64, 16, 16, 1, 1)) for case in cases) + (
        (236, "0uTnqGlxIVJ5", 128, "f16", False, "k1-16x16-mfma16-k-k-depth128-hhs", "K", "K", (16, 16, 16, 16, 1, 1)),
        (236, "0uTnqGnTfKr3", 128, "f32", False, "k1-16x16-mfma16-k-k-depth128", "K", "K", (16, 16, 16, 16, 1, 1)),
        (0, "0uTnqGkXUjiu", 32, "f16", True, "k1-64x64-mfma-32x32x8-hhs-compact", "K", "N", (64, 64, 32, 8, 1, 1)),
        (0, "0uTnqGkYsT9T", 32, "f32", True, "k1-64x64-mfma-32x32x8-compact", "K", "N", (64, 64, 32, 8, 1, 1)),
        (0, "0uTnqGkWnKxx", 32, "f16", False, "k1-64x64-mfma-32x32x8-hhs", "K", "N", (64, 64, 32, 8, 1, 1)),
        (0, "0uTnqGkWxYyG", 32, "f32", False, "k1-64x64-mfma-32x32x8", "K", "N", (64, 64, 32, 8, 1, 1)),
        (236, "0uTnqGnNTUu6", 128, "f16", True, "k1-16x16-mfma16-k-k-depth128-hhs-compact", "K", "K", (16, 16, 16, 16, 1, 1)),
        (236, "0uTnqGosWf8g", 128, "f32", True, "k1-16x16-mfma16-k-k-depth128-compact", "K", "K", (16, 16, 16, 16, 1, 1)),
        (0, "0uTnqGnHmuur", 32, "f16", True, "k1-128x16-mfma16-k-k-hhs-compact",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (0, "0uTnqGonqgvD", 32, "f32", True, "k1-128x16-mfma16-k-k-compact",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (0, "0uTnqGlsplrY", 32, "f16", False, "k1-128x16-mfma16-k-k-hhs",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (0, "0uTnqGnPPa5K", 32, "f32", False, "k1-128x16-mfma16-k-k",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (123, "0uTnqGnL8KbM", 64, "f16", True, "k1-128x16-mfma16-k-k-hhs-compact-depth64",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (123, "0uTnqGopdZaG", 64, "f32", True, "k1-128x16-mfma16-k-k-compact-depth64",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (123, "0uTnqGlvyGfn", 64, "f16", False, "k1-128x16-mfma16-k-k-hhs-depth64",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (123, "0uTnqGnRZigP", 64, "f32", False, "k1-128x16-mfma16-k-k-depth64",
         "K", "K", (128, 16, 16, 16, 2, 1)),
        (45, "0uTnqGnIxDvv", 32, "f16", True, "k1-16x128-mfma16-k-k-hhs-compact",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (45, "0uTnqGop9vgP", 32, "f32", True, "k1-16x128-mfma16-k-k-compact",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (45, "0uTnqGlu6UIc", 32, "f16", False, "k1-16x128-mfma16-k-k-hhs",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (45, "0uTnqGnPJtNG", 32, "f32", False, "k1-16x128-mfma16-k-k",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (170, "0uTnqGnLjDXw", 64, "f16", True, "k1-16x128-mfma16-k-k-hhs-compact-depth64",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (170, "0uTnqGorkzTb", 64, "f32", True, "k1-16x128-mfma16-k-k-compact-depth64",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (170, "0uTnqGlwOAOP", 64, "f16", False, "k1-16x128-mfma16-k-k-hhs-depth64",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (170, "0uTnqGnTEW98", 64, "f32", False, "k1-16x128-mfma16-k-k-depth64",
         "K", "K", (16, 128, 16, 16, 1, 2)),
        (88, "0uTnqGhUWjC9", 64, "f16", True, "k1-128x32-mfma-32x32x8-a-m-b-k-hhs-compact",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (176, "0uTnqGhX6Ifi", 64, "f16", True, "k1-128x32-mfma-32x32x8-a-m-b-k-hhs-compact",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (88, "0uTnqGg9SNAg", 64, "f16", False, "k1-128x32-mfma-32x32x8-a-m-b-k-hhs",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (176, "0uTnqGgAd5DT", 64, "f16", False, "k1-128x32-mfma-32x32x8-a-m-b-k-hhs",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (88, "0uTnqGiumASw", 64, "f32", True, "k1-128x32-mfma-32x32x8-a-m-b-k-compact",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (176, "0uTnqGixPoPk", 64, "f32", True, "k1-128x32-mfma-32x32x8-a-m-b-k-compact",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (88, "0uTnqGhaa2V4", 64, "f32", False, "k1-128x32-mfma-32x32x8-a-m-b-k",
         "M", "K", (128, 32, 32, 8, 1, 1)),
        (176, "0uTnqGhcySUF", 64, "f32", False, "k1-128x32-mfma-32x32x8-a-m-b-k",
         "M", "K", (128, 32, 32, 8, 1, 1)),
    )
    for index, uid, depth, cd, compact, name, a_axis, b_axis, geometry in cases:
        m, n, matrix_extent, matrix_k, fragments_m, fragments_n = geometry
        wide = matrix_extent == 32
        waves_m, waves_n = m // (matrix_extent * fragments_m), n // (matrix_extent * fragments_n)
        threads = waves_m * waves_n * 64
        workgroup_x = m // fragments_m
        workgroup = f"[{workgroup_x}, {threads // workgroup_x}, 1]"
        aliases = (m, n, matrix_extent) == (128, 32, 32)
        aligned_m = aliases and index == 176
        m_multiple = 8 if depth == 128 or aligned_m else 1
        cache = 3 if depth == 128 or aligned_m else 0
        store_width = 4 if (depth == 128 and compact) or aligned_m else 1
        source_swap = str(not ((depth == 128 and compact) or aligned_m)).lower()
        typed = (base.replace("DepthU: 32", f"DepthU: {depth}")
                 .replace("MatrixInstruction: [16, 16, 16, 1]",
                          f"MatrixInstruction: [{matrix_extent}, {matrix_extent}, {matrix_k}, 1]")
                 .replace("AssertFree0ElementMultiple: 1", f"AssertFree0ElementMultiple: {m_multiple}")
                 .replace("MIWaveTile: [1, 1]", f"MIWaveTile: [{fragments_m}, {fragments_n}]"))
        if a_axis == "M":
            typed = (typed.replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
                     .replace("TransposeA: true", "TransposeA: false"))
        if b_axis == "N":
            typed = (typed.replace("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]")
                     .replace("TransposeB: false", "TransposeB: true"))
        if cd == "f16":
            typed = typed.replace("DestDataType: 0", "DestDataType: 4")
        if compact:
            typed = (typed.replace("UseBias: 1", "UseBias: 0")
                     .replace("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0")
                     .replace("Activation: true", "Activation: false")
                     .replace("ActivationType: hipblaslt_all", "ActivationType: none"))
            if not wide or aliases:
                typed = typed.replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: []")
        width = 8 if aliases else 1 if wide else depth // 16
        fixture = typed + f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {m}
  MacroTile1: {n}
  WorkGroup: {workgroup}
  NumThreads: {threads}
  MIWaveGroup: [{waves_m}, {waves_n}]
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  SourceSwap: {source_swap}
  MIArchVgpr: false
  NonTemporalA: {cache}
  NonTemporalB: {cache}
  StoreVectorWidth: {store_width}
  ActivationFuncCall: {str(not compact).lower()}
  GlobalReadVectorWidthA: {width}
  GlobalReadVectorWidthB: {width}
  GlobalWriteVectorWidth: 1
"""
        path.write_text(fixture)
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k1-yaml", path]))["solutions"]
        abi, other = ("standalone-v3-104", "standalone-v3") if compact else ("standalone-v3", "standalone-v3-104")
        if (row.get("status"), row.get("configuration"), row.get("launch_abi", "standalone-v3"), row.get("depth_u"),
                row.get("cd_format"), row.get("a_contiguous_axis"), row.get("b_contiguous_axis")) != (
                "accepted", name, abi, depth, cd, a_axis, b_axis):
            raise ValueError(f"gfx90a fixed grouped selected the wrong request or ABI: {row!r}")
        source, named, rejected = (work / f"{name}-{uid}-{kind}.s" for kind in ("source", "named", "rejected"))
        emit = [args.program, "--emit-k1-yaml", path, "--output"]
        index_arg = ["--solution-index", str(index)]
        subprocess.run([*emit, source, "--launch-abi", abi, *index_arg], check=True)
        request = [args.program, "--emit-config", name, "--target", "gfx90a", "--output"]
        subprocess.run([*request, named], check=True)
        size = 104 if compact else 144
        packet = {**reference, "kernel": {**reference["kernel"], "max_flat_workgroup_size": str(threads),
                                         "kernarg_segment_size": str(size)}, "args": [
            {**field, "value_type": cd} if field["name"] in ("C", "D") else field
            for field in reference["args"] if int(field["offset"]) < size]}
        if aliases:
            lds = 55296
        elif m == 128:
            lds = 26368 if depth == 32 else 52736
        elif n == 128:
            lds = 27776 if depth == 32 else 55424
        elif wide or depth == 128:
            lds = 25856
        else:
            lds = 14464 if depth == 32 else 28800
        opcode = rb"v_mfma_f32_32x32x8_?f16 " if wide else None
        verify_cdna_pair(args, source, named, packet, size, lds, target="gfx90a", matrix_opcode=opcode)
        if args.rocjitsu_runner:
            packet_mode = "compact" if compact else "full"
            replay = ("--gfx90a-k1-16x64", cd, str(depth), packet_mode, a_axis + b_axis)
            if aliases:
                replay = ("--gfx90a-k1-128x32", cd, packet_mode, str(index))
            elif fragments_m * fragments_n > 1 or wide or depth == 128:
                replay = ("--gfx90a-k1-next", cd, str(depth), packet_mode, f"{m}x{n}")
            replay_gfx90a(args, source.with_suffix(".o"), packet, *replay)
        for command in ([*emit, rejected, "--launch-abi", other, *index_arg],
                        [*request, rejected, "--operand-layout", "a-free-b-k" if a_axis == "K" else "b-k"],
                        [*request, rejected, "--prefetch", "1"]):
            fail = subprocess.run(command, capture_output=True)
            if fail.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx90a fixed grouped accepted a changed ABI, named operand layout or prefetch: {command!r}")
        mutations = (
            (f"SolutionUID: {uid}", "SolutionUID: unsupported"),
            ("TransposeA: true", "TransposeA: false") if a_axis == "K" else ("TransposeA: false", "TransposeA: true"),
            ("TransposeB: true", "TransposeB: false") if b_axis == "N" else ("TransposeB: false", "TransposeB: true"),
            (f"WorkGroup: {workgroup}", "WorkGroup: [32, 8, 1]"),
            (f"MIWaveTile: [{fragments_m}, {fragments_n}]",
             f"MIWaveTile: [{fragments_n}, {fragments_m}]" if fragments_m != fragments_n else "MIWaveTile: [3, 2]"),
            (f"MIWaveGroup: [{waves_m}, {waves_n}]", "MIWaveGroup: [3, 2]"),
            (f"AssertFree0ElementMultiple: {m_multiple}",
             f"AssertFree0ElementMultiple: {1 if m_multiple == 8 else 8}"),
            (f"SourceSwap: {source_swap}", f"SourceSwap: {str(source_swap == 'false').lower()}"),
            ("WorkGroupMapping: 8", "WorkGroupMapping: 1"),
            (f"GlobalReadVectorWidthA: {width}", "GlobalReadVectorWidthA: 16"),
            ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 4"),
            ("MIArchVgpr: false", "MIArchVgpr: true"),
            (f"NonTemporalB: {cache}", "NonTemporalB: 4"),
            (f"ActivationFuncCall: {str(not compact).lower()}", f"ActivationFuncCall: {str(compact).lower()}"),
        )
        if aliases or depth == 128 or fragments_m * fragments_n > 1:
            mutations += ((f"StoreVectorWidth: {store_width}",
                           f"StoreVectorWidth: {1 if store_width == 4 else 4}"),)
        if wide and compact and not aliases:
            mutations += (("BiasDataTypeList: [0, 4]", "BiasDataTypeList: [0, 7]"),)
        for old, change in mutations:
            path.write_text(fixture.replace(old, change))
            fail = subprocess.run([*emit, rejected, "--launch-abi", abi, *index_arg], capture_output=True)
            if fail.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx90a fixed grouped catalog accepted {change!r}")


def verify_gfx90a_k1_register128(args, work):
    selector = [args.program, "--emit-config", "k1-32x32-mfma16", "--target", "gfx90a", "--output"]
    scalar = work / "gfx90a-k1-scalar.s"
    layout = ["--operand-layout", "b-k"]
    subprocess.run([*selector, scalar, *layout], check=True)
    reference = metadata_contract(assemble(args, scalar, scalar.with_suffix(".o"), target="gfx90a"))
    if b"global_load_dwordx4" in scalar.read_bytes():
        raise ValueError("gfx90a grouped default must keep scalar staging")

    def verify_prefetch_depths(profile, qualifiers, default_assembly, wide):
        assemblies = {default_assembly}
        for prefetch in (0, 1):
            first, repeat = (work / f"gfx90a-k1-{profile}-pgr{prefetch}-{kind}.s" for kind in ("first", "repeat"))
            for path in (first, repeat):
                subprocess.run([*selector, path, "--prefetch", str(prefetch), *layout, *qualifiers], check=True)
            assembly = verify_cdna_pair(args, first, repeat, reference, 144, 12928)
            if ((b"global_load_dwordx4" in assembly) != wide or b"global_load_ushort" not in assembly or
                    assembly in assemblies):
                raise ValueError(f"gfx90a grouped {profile} must use its own staging at prefetch {prefetch}")
            assemblies.add(assembly)

    verify_prefetch_depths("scalar", (), scalar.read_bytes(), False)

    for profile, load_sites in (("register128", 3), ("register128-b", 3), ("register128-ab", 6)):
        wide, repeated = (work / f"gfx90a-k1-{profile}-{kind}.s" for kind in ("first", "repeat"))
        for path in (wide, repeated):
            subprocess.run([*selector, path, *layout, "--lds-copy", profile], check=True)
        assembly = verify_cdna_pair(args, wide, repeated, reference, 144, 12928)
        if assembly.count(b"global_load_dwordx4 ") != load_sites or b"global_load_ushort" not in assembly:
            raise ValueError(f"gfx90a grouped {profile} requires the selected wide loads and scalar fallback")

        verify_prefetch_depths(profile, ("--lds-copy", profile), assembly, True)

        for qualifiers in ((), ("--operand-layout", "a-free-b-k"),
                           (*layout, "--depth-u", "64"), (*layout, "--cd-format", "f16"),
                           ("--prefetch", "0", *layout, "--depth-u", "64"),
                           ("--prefetch", "0", "--operand-layout", "a-free-b-k"),
                           ("--prefetch", "1", *layout, "--cd-format", "f16")):
            rejected = work / "gfx90a-k1-register128-rejected.s"
            run = subprocess.run([*selector, rejected, *qualifiers, "--lds-copy", profile], capture_output=True)
            if run.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx90a grouped {profile} admitted {qualifiers}")


def verify_gfx942_register_rotation(args, work):
    profile = "k1-register128-pgr2-rotate"
    control = work / "gfx942-k1-register128-first.s"
    reference = metadata_contract(assemble(args, control, work / "rotation-reference.o", target="gfx942"))
    first, repeat = (work / f"gfx942-rotation-{kind}.s" for kind in ("first", "repeat"))
    command = [args.program, "--emit-config", profile, "--target", "gfx942", "--output"]
    for path in (first, repeat):
        subprocess.run([*command, path], check=True)
    assembly = verify_cdna_pair(args, first, repeat, reference, 144, 6528, target="gfx942")
    if (assembly == control.read_bytes() or assembly.count(b"global_load_dwordx4 ") <= 6
            or b"global_load_ushort" not in assembly):
        raise ValueError("gfx942 grouped rotation requires two wide phases and the scalar fallback")
    rejected = work / "gfx942-rotation-rejected.s"
    bad_requests = ([*command, rejected, "--prefetch", "1"],
                    [*command, rejected, "--lds-copy", "register128-b"],
                    [*command, rejected, "--operand-layout", "b-k"],
                    [args.program, "--emit-config", profile, "--target", "gfx90a", "--output", rejected])
    for request in bad_requests:
        result = subprocess.run(request, capture_output=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError("gfx942 grouped rotation accepted an unverified configuration")


def verify_grouped_mfma32(args, work):
    reference = metadata_contract(assemble(args, args.reference, work / "mfma32-reference.o"))
    for precision, suffix in (("f16", "-hhs"), ("f32", "")):
        profile = "k1-64x64-mfma-32x32x8" + suffix
        expected = {
            **reference,
            "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"},
            "args": [{**field, "value_type": precision} if field["name"] in ("C", "D") else field
                     for field in reference["args"]],
        }
        command = [args.program, "--emit-config", profile, "--target"]
        for target, depth, lds in (("gfx90a", 32, 25856), ("gfx942", 32, 25856), ("gfx942", 64, 51712)):
            qualifiers = ("--depth-u", "64") if depth == 64 else ()
            first, repeat = (work / f"{target}-{precision}-{depth}-{attempt}.s" for attempt in ("first", "repeat"))
            for output in (first, repeat):
                subprocess.run([*command, target, "--output", output, *qualifiers], check=True)
            verify_cdna_pair(args, first, repeat, expected, 144, lds, target=target,
                             matrix_opcode=rb"v_mfma_f32_32x32x8_?f16 ", require_spill_free=True)
        incompatible = (("--prefetch", "1"), ("--operand-layout", "b-k"),
                        ("--cd-format", "bf16"), ("--ab-format", "bf16"))
        for qualifiers in (("--depth-u", "128"), *incompatible,
                           *(("--depth-u", "64", *option) for option in incompatible)):
            rejected = work / f"gfx942-{precision}-rejected.s"
            result = subprocess.run([*command, "gfx942", "--output", rejected, *qualifiers], capture_output=True)
            if result.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 grouped MFMA32 accepted {qualifiers}")
    verify_grouped_bf16_mfma32(args, work, reference)


def verify_grouped_bf16_mfma32(args, work, reference):
    expected = {
        **reference,
        "kernel": {**reference["kernel"], "max_flat_workgroup_size": "256"},
        "args": [{**field, "value_type": "bf16"} if field["name"] in ("A", "B", "C", "D") else field
                 for field in reference["args"]],
    }
    profile = "k1-64x128-mfma-32x32x8-bbs"
    command = [args.program, "--emit-config", profile, "--target", "gfx942", "--output"]
    first, repeat = (work / f"gfx942-bbs-{attempt}.s" for attempt in ("first", "repeat"))
    for output in (first, repeat):
        subprocess.run([*command, output], check=True)
    verify_cdna_pair(args, first, repeat, expected, 144, 30976, target="gfx942",
                     matrix_opcode=rb"v_mfma_f32_32x32x8(?:_bf16|bf16_1k) ", require_spill_free=True)
    rejected = work / "gfx942-bbs-rejected.s"
    for qualifiers in (("--depth-u", "64"), ("--depth-u", "128"), ("--prefetch", "1"),
                       ("--operand-layout", "b-k"), ("--cd-format", "f16"), ("--lds-copy", "register128")):
        result = subprocess.run([*command, rejected, *qualifiers], capture_output=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 grouped BF16 MFMA32 accepted {qualifiers}")


FP8_NATIVE_HASHES = {
    "a": {
        3: "95d1b7080f13b96fc340a86f8d0eb089e7a436924441f10974a954bb9f8c6173",
        7: "f4811d5a44838e3ce803f17da1763fc5ffc387de1c63f324f647dddb73eedc16",
        35: "a509df6efc2f6d3cf7062bb66dfc258de67545b7f608bed5aea31c3d08312311",
        40: "ac22b27768ce67acd7993720339a6b9450f83bfe31c65bee0a4cf35efc5fd3c8",
        69: "5958d783bf49b998a278336171616785d7bff8d53620cd53143324bcb0299f55",
        258: "d2296dee79e2838c42828b285578bb8eb52a5d2861fab103b048f49495d65351",
    },
    "b": {
        3: "f1bca6aab177251fcaa64f2037fce8f0c3d9e308e27a86817234436aa92ae8e0",
        7: "a7ca70fb285850b7d0a7cc7096fd350245f88c3000e88d8d42220ebe8d844ae6",
        35: "25087bbac57ddf6322692a72046df91d22cf5c0414d916e126223c085de867c5",
        40: "53a019dd3057f9ba03547dfa44e30c1b0de11b9920b0907ec749ccce57a22b7b",
        69: "6ed8d3e216e9e115b7c4f55bf19eed8b0919f0a306614656aff2391b5f37d402",
        258: "52e255812722748850ab09db5a40c379f0c01501e375b19b9396799ec55c881c",
    },
}


FP8_MN_NATIVE_IMAGES = {
    (32, "a"): ("mn-row3-a.hsaco", "43fc391cbf84b9b7f08354f173a87a900afea72a63e1ab90aafd8a0874118c20"),
    (32, "b"): ("mn-row84-b.hsaco", "476a45b1c56e9300cf760faf6d8de1da60d1116fdf297430f8deaa23a1811e33"),
    (64, "a"): ("mn-row34-a.hsaco", "7323a452ad935fd4ea784ad288bedf467c948d7dee09c20e43a6c31dca70c9b0"),
    (64, "b"): ("mn-row34-b.hsaco", "d534ce208f7477676af60d8edc89bdd91cb0ad3508e1c7a78482294f2e757fce"),
    (128, "a"): ("mn-row401-a.hsaco", "423fa6d6e2eacf595200e36e67314472a87c56baf0192cb6a25942f4ae9e3b04"),
    (128, "b"): ("mn-row401-b.hsaco", "bb26ced6ad0aba0b7f065a952b242c31310909941ee1976bcc6693a61431da0e"),
}


def fp8_linked_symbol(args, image, expected):
    dump = subprocess.check_output([args.llvm_readobj, "--notes", image], text=True)
    linked = metadata_contract(dump)
    fields = ("kernarg_segment_size", "kernarg_segment_align", "max_flat_workgroup_size", "wavefront_size")
    if (linked["version"] != expected["version"] or linked["args"] != expected["args"]
            or any(linked["kernel"][field] != expected["kernel"][field] for field in fields)):
        raise ValueError(f"{image} changed the 160-byte gfx942 FP8 launch contract")
    return linked["kernel"]["name"]


def verify_grouped_fp8_replay(args, first, repeat, side, expected, rows, columns, depth):
    objects = [source.with_suffix(".o") for source in (first, repeat)]
    images = [obj.with_suffix(".hsaco") for obj in objects]
    native_images = []
    if args.fp8_native_dir:
        if (rows, columns) == (16, 16):
            native_references = (FP8_MN_NATIVE_IMAGES[depth, side],)
        else:
            native_rows = {(32, 16, 64): (35, 258), (64, 16, 32): (3,),
                           (64, 16, 128): (69,), (16, 64, 32): (7,),
                           (16, 64, 64): (40,)}[rows, columns, depth]
            native_references = tuple((f"row{row}-{side}.hsaco", FP8_NATIVE_HASHES[side][row])
                                      for row in native_rows)
        for name, pin in native_references:
            image = args.fp8_native_dir / name
            if sha256(image.read_bytes()).hexdigest() != pin:
                raise ValueError(f"{image} is not the pinned gfx942 FP8 original for {name}")
            native_images.append(image)
    for obj, image in zip(objects, images):
        subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
    require_equal_bytes(images[0].read_bytes(), images[1].read_bytes(), "gfx942 FP8 linked code objects")

    fault_counts = {"a": (1343, 1339), "b": (1302, 1295)}[side]
    env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
    samples = ("aligned", "tail")
    if rows == 32:
        fixture, depth_option = "--gfx942-k1-fp8-row35-native", []
        samples += ("epilogue-tail", "epilogue-late-fault")
    elif (rows, columns) == (16, 16):
        fixture = "--gfx942-k1-fp8-16x16-am-bn-native"
        depth_option = [] if depth == 32 else [str(depth)]
        samples += ("epilogue-tail",)
    elif columns == 64:
        fixture = "--gfx942-k1-fp8-16x64-native"
        depth_option = [] if depth == 64 else [str(depth)]
    else:
        fixture, depth_option = "--gfx942-k1-fp8-64x16-native", [str(depth)]
    for image in (images[0], *native_images):
        symbol = fp8_linked_symbol(args, image, expected)
        for sample in samples:
            aligned = sample == "aligned"
            m, n, k, batches = (rows, columns, depth, 1) if aligned else (rows + 8, columns + 3, 2 * depth + 1, 2)
            shape = f"{m}x{n}x{k}"
            cells = 2 * m * n * batches
            padding = 2 * batches * (8 * n + 16)
            for route, stride, altered in zip(("packed", "external"), (m + 4, 0), fault_counts):
                command = [args.rocjitsu_runner, args.rocjitsu_config, image, symbol,
                           fixture, sample, route, side, *depth_option]
                output = subprocess.check_output(command, env=env, text=True)
                receipts = [
                    f"{route} FNUZ {side.upper()} {shape}, {batches} batches per record: "
                    f"{cells} exact FP16 D, {padding} untouched padding slots, "
                    "32 D guard slots, and both records with guards match",
                ]
                if sample.startswith("epilogue-"):
                    receipts.append("M-row alpha vectors, FP32/FP16 D-row bias and ReLU/Clamp, "
                                    f"bias batch stride {stride}")
                if sample == "epilogue-late-fault":
                    receipts.append(f"Dropped Clamp changed {altered} active D slots in the second record only")
                if output.splitlines() != receipts:
                    raise ValueError(f"{image} {sample} {route} returned unexpected replay results\n{output}")
                print(output, end="")


def verify_grouped_fp8(args, work, side, rows=32, depth=64, columns=16):
    reference = metadata_contract(assemble(args, args.reference, work / "fp8-reference.o"))
    workgroup_size = rows * columns // 4
    lds_bytes = {(16, 16, 32): 6528, (16, 16, 64): 12928, (16, 16, 128): 25856,
                 (32, 16, 64): 15104, (64, 16, 32): 13824, (64, 16, 64): 27648,
                 (64, 16, 128): 55296, (16, 64, 32): 14464, (16, 64, 64): 28800}[rows, columns, depth]
    expected = gfx942_fp8_metadata(reference, side, 160, workgroup_size, scaled=True)
    if expected["version"] != 3 or len(expected["args"]) != 31:
        raise ValueError("gfx942 grouped scaled FP8 requires 31 v3 launch fields")

    profile = f"k1-{rows}x{columns}-mfma16-fp8-{side}-scaled"
    use_mn_layout = (rows, columns) == (16, 16)
    default_depth = 32 if use_mn_layout else 64
    if use_mn_layout:
        profile += "-a-m-b-n"
    if depth != default_depth:
        profile += f"-depth{depth}"
    command = [args.program, "--emit-config", profile, "--target"]
    first, repeat = (work / f"gfx942-grouped-fp8-{attempt}.s" for attempt in ("first", "repeat"))
    for output in (first, repeat):
        subprocess.run([*command, "gfx942", "--output", output], check=True)
    assembly = verify_cdna_pair(args, first, repeat, expected, 160, lds_bytes, target="gfx942",
                                require_spill_free=depth != 128)
    if depth == 128:
        observed = metadata_contract(subprocess.check_output(
            [args.llvm_readobj, "--notes", first.with_suffix(".o")], text=True))
        if any(int(observed["kernel"][field]) for field in ("private_segment_fixed_size", "vgpr_spill_count")):
            raise ValueError("gfx942 grouped DepthU128 FP8 allocated private scratch or spilled vector registers")
    if b"global_load_ubyte" not in assembly or b"v_cvt_f32_fp8" not in assembly:
        raise ValueError(f"gfx942 grouped FP8 {side.upper()} must load one-byte values and widen FNUZ before MFMA")

    rejected = work / "gfx942-grouped-fp8-rejected.s"
    invalid_requests = (
        ("gfx90a", ()), ("gfx950", ()),
        ("gfx942", ("--prefetch", "1")),
        ("gfx942", ("--operand-layout", "b-k")), ("gfx942", ("--cd-format", "bf16")),
        ("gfx942", ("--narrow-split-workspace", "2")),
    )
    if use_mn_layout:
        invalid_requests += (("gfx942", ("--operand-layout", "a-free-b-k")),)
    if columns == 64:
        invalid_requests += (("gfx942", ("--operand-layout", "a-free")),)
    wrong_depths = tuple(("gfx942", ("--depth-u", str(other))) for other in (32, 64, 128) if other != depth)
    for target, options in (*invalid_requests, *wrong_depths):
        result = subprocess.run([*command, target, "--output", rejected, *options], capture_output=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx942 grouped FP8 accepted {target} {options}")
    if args.rocjitsu_runner:
        verify_grouped_fp8_replay(args, first, repeat, side, expected, rows, columns, depth)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda value: Path(value).resolve())
    parser.add_argument("--target", choices=("gfx942", "gfx90a"), default="gfx942")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--grouped-mfma32", action="store_true")
    mode.add_argument("--grouped-fp8", action="store_true")
    mode.add_argument("--grouped-fp8-a", action="store_true")
    mode.add_argument("--grouped-fp8-16x16-mn", choices=("a", "b"))
    mode.add_argument("--grouped-fp8-16x64", choices=("a", "b"))
    mode.add_argument("--grouped-fp8-64x16", choices=("a", "b"))
    parser.add_argument("--fp8-depth", choices=(32, 64, 128), type=int)
    add_gfx90a_replay_arguments(parser)
    parser.add_argument("--fp8-native-dir", type=lambda value: Path(value).resolve())
    args = parser.parse_args()
    if args.fp8_depth is not None and not (args.grouped_fp8_16x16_mn or args.grouped_fp8_64x16
                                           or args.grouped_fp8_16x64):
        parser.error("--fp8-depth requires a 16x16 M/N, 16x64, or 64x16 grouped FP8 profile")
    if args.grouped_fp8_16x64 and args.fp8_depth not in (None, 32):
        parser.error("--grouped-fp8-16x64 uses DepthU64 by default and supports --fp8-depth 32")
    if args.grouped_fp8_64x16 and args.fp8_depth == 64:
        parser.error("--grouped-fp8-64x16 uses DepthU64 by default")
    fp8_replay = (args.grouped_fp8 or args.grouped_fp8_a or args.grouped_fp8_16x16_mn
                  or args.grouped_fp8_16x64 or args.fp8_depth is not None)
    if fp8_replay:
        replay_inputs = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
        if (any(replay_inputs) or args.fp8_native_dir) and (not all(replay_inputs) or args.target != "gfx942"):
            parser.error("gfx942 grouped FP8 replay requires --target gfx942, --rocjitsu-runner, --rocjitsu-config and --ld-lld")
    else:
        if args.fp8_native_dir or (args.grouped_fp8_64x16 and args.rocjitsu_runner):
            parser.error("FP8 replay requires a 16x16 M/N, 32x16, or 64x16 profile with a pinned replay fixture")
        validate_gfx90a_replay_arguments(parser, args)
    with TemporaryDirectory(prefix="tl-k1-yaml-") as work:
        if args.grouped_mfma32:
            verify_grouped_mfma32(args, Path(work))
        elif args.grouped_fp8_16x16_mn:
            verify_grouped_fp8(args, Path(work), args.grouped_fp8_16x16_mn, rows=16, depth=args.fp8_depth or 32)
        elif args.grouped_fp8_16x64:
            verify_grouped_fp8(args, Path(work), args.grouped_fp8_16x64, rows=16, columns=64,
                               depth=args.fp8_depth or 64)
        elif args.grouped_fp8_64x16:
            verify_grouped_fp8(args, Path(work), args.grouped_fp8_64x16, rows=64, depth=args.fp8_depth or 64)
        elif args.grouped_fp8 or args.grouped_fp8_a:
            verify_grouped_fp8(args, Path(work), "a" if args.grouped_fp8_a else "b")
        elif args.target == "gfx90a":
            verify_gfx90a_catalog(args, Path(work))
            verify_gfx90a_hhs_catalog(args, Path(work))
            verify_gfx90a_fixed_grouped_catalog(args, Path(work))
            verify_gfx90a_k1_register128(args, Path(work))
        else:
            verify_catalog(args, Path(work))
            verify_gfx942_full_deep_catalog(args, Path(work))
            verify_gfx942_compact_catalog(args, Path(work))
            verify_gfx942_register128(args, Path(work))
            verify_gfx942_register_rotation(args, Path(work))


if __name__ == "__main__":
    main()
