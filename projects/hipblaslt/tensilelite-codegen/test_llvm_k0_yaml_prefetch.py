# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx950 prefetch schedules and the retargeted CDNA launch contracts."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract, verify_object
from test_llvm_ordinary_kernel import (
    assemble, kernel_descriptor, scalar_staging_assembly, verify_abi, verify_lds_sequence,
    verify_wide_staging,
)


K0_YAML = """\
ArchitectureName: gfx950
Solutions:
- SolutionIndex: 0
  MacroTile0: 32
  MacroTile1: 32
  DepthU: 32
  WavefrontSize: 64
  WorkGroup: [32, 8, 1]
  MatrixInstruction: [16, 16, 16, 1]
  PrefetchGlobalRead: 1
"""

K0_CATALOG = """\
ArchitectureName: gfx950
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 0
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [1, 3, 2]
  TransposeA: true
  TransposeB: true
  Batched: true
  StridedBatched: true
  GroupedGemm: false
DefaultSolution:
  DepthU: -1
  PrefetchGlobalRead: 2
  WavefrontSize: 64
  ISA: [9, 5, 0]
  WorkGroup: [32, 8, 1]
  MatrixInstruction: [16, 16, 32, 1]
  MIWaveGroup: [2, 2]
  NumThreads: 256
  LocalSplitU: 1
Solutions:
- SolutionIndex: 0
  MacroTile0: 256
  MacroTile1: 256
- SolutionIndex: 54
  MacroTile0: 64
  MacroTile1: 64
  DepthU: 32
  MIWaveTile: [2, 2]
- SolutionIndex: 55
  MacroTile0: 64
  MacroTile1: 32
  DepthU: 32
  MIWaveTile: [2, 1]
- SolutionIndex: 62
  MacroTile0: 32
  MacroTile1: 64
  DepthU: 32
  MIWaveTile: [1, 2]
"""

HHS_CATALOG = """\
ArchitectureName: gfx950
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 4
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [1, 3, 2]
  Batched: true
  StridedBatched: true
DefaultSolution:
  GlobalSplitU: 0
Solutions:
- SolutionIndex: 0
  GlobalSplitU: 1
  MacroTile0: 32
  MacroTile1: 32
  DepthU: 32
  WavefrontSize: 64
  WorkGroup: [32, 8, 1]
  MatrixInstruction: [16, 16, 16, 1]
  PrefetchGlobalRead: 1
"""


def verify_prefetch(mode, assembly, *, carried_copies=False, backend_opt_level=2):
    # The pinned backend emits four half loads for A and four for B per tile.
    instructions = [line.strip() for line in assembly.splitlines()]

    def ops(mnemonic):
        return [i for i, op in enumerate(instructions) if op.startswith(mnemonic)]

    loads = ops("global_load_ushort ")
    writes = ops("ds_write_b16 ")
    mfmas = ops("v_mfma_f32_16x16x16_f16 ")
    barriers = ops("s_barrier")
    reads = ops("ds_read_")
    if len(mfmas) != 2 or len(barriers) != 2 or len(writes) != 16 or not reads:
        raise ValueError(f"prefetch {mode}: missing the two-step MFMA and LDS bank sequence")
    if len([i for i in loads if i < reads[0]]) != 8 * (mode + 1):
        raise ValueError(f"prefetch {mode}: wrong number of global half loads before reading LDS")
    if mode == 0:
        if len(loads) < 16 or loads[8] < barriers[1]:
            raise ValueError("prefetch 0: next block does not load after the release barrier")
    elif mode == 1:
        verify_lds_sequence(assembly, 256)
    else:
        primed = [i for i in loads if writes[7] < i < barriers[0]]
        ahead = [i for i in loads if barriers[0] < i < reads[0]]
        if len(primed) != 8 or len(ahead) != 8 or not barriers[1] < writes[8]:
            raise ValueError("prefetch 2: prologue or loop did not issue its extra group")
        saved = sorted(instructions[i].split()[1].rstrip(",") for i in primed)
        if carried_copies:
            # With both paths in the function, the allocator can copy the
            # primed registers at the loop entry before the younger reads.
            copies = {}
            for op in instructions[primed[-1] + 1:ahead[0]]:
                move = re.fullmatch(r"v_mov_b32_e32 (v\d+), (v\d+)", op)
                if move and move[2] in saved:
                    copies[move[2]] = move[1]
            saved = sorted(copies.get(register, register) for register in saved)
        staged = sorted(instructions[i].split(",")[1].split()[0] for i in writes[8:])
        if saved != staged:
            raise ValueError("prefetch 2: first publication does not consume the primed registers")
        # Level 1 can wait for the primed group before issuing the younger reads.
        first_read = ahead[0] if carried_copies or backend_opt_level == 1 else primed[0]
        if any("vmcnt(" in op for op in instructions[first_read:mfmas[-1]]):
            raise ValueError("prefetch 2: an early global wait drains the queue before MFMA")


def verify_indexed_catalog(args, work, baseline):
    catalog = work / "catalog.yaml"
    a_free_catalog = K0_CATALOG.replace("[3, 0, 2]", "[0, 3, 2]").replace("TransposeA: true", "TransposeA: false")
    variants = [
        ("default", K0_CATALOG), ("a-free", a_free_catalog),
        ("b-k", K0_CATALOG.replace("[1, 3, 2]", "[3, 1, 2]").replace("TransposeB: true", "TransposeB: false")),
        ("a-free-b-k", a_free_catalog.replace("[1, 3, 2]", "[3, 1, 2]").replace("TransposeB: true", "TransposeB: false")),
    ]
    for layout, yaml in variants:
        catalog.write_text(yaml)
        options = () if layout == "default" else ("--operand-layout", layout)
        for index, config in ((54, "64x64"), (55, "64x32"), (62, "32x64")):
            selected = work / f"catalog-{layout}-{index}.s"
            named = work / f"named-{layout}-{index}.s"
            subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", selected,
                            "--solution-index", str(index)], check=True)
            subprocess.run([args.program, "--emit-config", f"k0-{config}-256-mfma32", "--output", named, *options],
                           check=True)
            require_equal_bytes(named.read_bytes(), selected.read_bytes(), f"{layout} catalog index {index}")
            assemble(args, selected, selected.with_suffix(".o"))
            if layout != "default" and selected.read_bytes() == (work / f"catalog-default-{index}.s").read_bytes():
                raise ValueError(f"catalog index {index} ignored the operand layout {layout}")

    catalog.write_text(K0_YAML.replace("SolutionIndex: 0", "SolutionIndex: 200"))
    alias = work / "catalog-200.s"
    subprocess.run([args.program, "--emit-k0-yaml", catalog, "--target", "gfx950", "--output", alias,
                    "--solution-index", "200", "--scheduler", "default"], check=True)
    require_equal_bytes(baseline.read_bytes(), alias.read_bytes(), "ordinary geometry at catalog index 200")

    catalog.write_text(K0_YAML.replace("DepthU: 32", "DepthU: 64"))
    yaml_depth64, named_depth64 = work / "yaml-depth64.s", work / "named-depth64.s"
    subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", yaml_depth64], check=True)
    subprocess.run([args.program, "--emit-config", "k0", "--output", named_depth64, "--depth-u", "64"],
                   check=True)
    require_equal_bytes(named_depth64.read_bytes(), yaml_depth64.read_bytes(), "K0 DepthU 64 from YAML")
    assemble(args, yaml_depth64, yaml_depth64.with_suffix(".o"))

    catalog.write_text(K0_CATALOG.replace("DepthU: 32", "DepthU: 64"))
    yaml_mfma32, named_mfma32 = work / "yaml-mfma32-depth64.s", work / "named-mfma32-depth64.s"
    subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", yaml_mfma32,
                    "--solution-index", "62"], check=True)
    subprocess.run([args.program, "--emit-config", "k0-32x64-256-mfma32", "--output", named_mfma32,
                    "--depth-u", "64"], check=True)
    require_equal_bytes(named_mfma32.read_bytes(), yaml_mfma32.read_bytes(), "MFMA32 K0 DepthU 64 from YAML")
    assemble(args, yaml_mfma32, yaml_mfma32.with_suffix(".o"))

    origami = K0_CATALOG + """\
- SolutionIndex: 301
  MacroTile0: 96
  MacroTile1: 128
  DepthU: 32
  MIWaveTile: [3, 4]
- SolutionIndex: 302
  MacroTile0: 160
  MacroTile1: 32
  DepthU: 32
  MIWaveTile: [5, 1]
- SolutionIndex: 303
  MacroTile0: 64
  MacroTile1: 256
  DepthU: 32
  MIWaveTile: [2, 8]
"""
    verify_origami_catalog(args, work, origami)

    rejected = work / "invalid-catalog.s"
    command = [args.program, "--emit-k0-yaml", catalog, "--output", rejected, "--solution-index"]
    for yaml, index, diagnostic in (
        (K0_CATALOG, "1337", b"exactly one solution with index 1337"),
        (K0_CATALOG.replace("SolutionIndex: 55", "SolutionIndex: 54"), "54", b"exactly one solution with index 54"),
        (K0_CATALOG, "0", b"Unsupported K0 YAML macro tile"),
        (K0_CATALOG.replace("DepthU: 32", "DepthU: 64"), "54", b"Unsupported K0 depth_u"),
        (K0_CATALOG.replace("MIWaveTile: [2, 2]", "MIWaveTile: [1, 4]"), "54", b"Unsupported K0 MIWaveTile"),
        (K0_CATALOG.replace("GroupedGemm: false", "GroupedGemm: true"), "54", b"GroupedGemm disabled"),
        (K0_CATALOG.replace("  DataType: 4", "  DataType: 4\n  DataTypeB: 7"), "54", b"requires matching FP16 or BF16 A/B"),
        (K0_CATALOG.replace("[3, 0, 2]", "[0, 2, 3]"), "54", b"Unsupported K0 ProblemType.IndexAssignments"),
        (a_free_catalog.replace("TransposeA: false", "TransposeA: true"), "54", b"Unsupported K0 ProblemType.TransposeA"),
        (K0_CATALOG.replace("TransposeB: true", "TransposeB: false"), "54", b"Unsupported K0 ProblemType.TransposeB"),
        (K0_CATALOG.replace("[1, 3, 2]", "[1, 2, 3]"), "54", b"Unsupported K0 ProblemType.IndexAssignments"),
        (a_free_catalog.replace("ISA: [9, 5, 0]", "ISA: [9, 4, 2]"), "54", b"does not match ArchitectureName gfx950"),
        (K0_CATALOG.replace("GroupedGemm: false", "GroupedGemm: false\n  UseE: true"), "54",
         b"Unsupported K0 ProblemType.UseE"),
        (K0_CATALOG, "-1", b"Expected an unsigned integer for --solution-index"),
    ):
        catalog.write_text(yaml)
        result = subprocess.run([*command, index], capture_output=True)
        if result.returncode == 0 or result.stdout or rejected.exists() or diagnostic not in result.stderr:
            raise ValueError(f"invalid catalog selection {index} was not rejected with {diagnostic!r}")


def verify_origami_catalog(args, work, yaml):
    catalog = work / "origami.yaml"
    select = [args.program, "--emit-k0-yaml", catalog]
    catalog.write_text(yaml)
    for index, m, n in ((301, 96, 128), (302, 160, 32), (303, 64, 256)):
        selected, named = work / f"catalog-{m}x{n}.s", work / f"named-{m}x{n}.s"
        subprocess.run([*select, "--output", selected, "--solution-index", str(index)], check=True)
        subprocess.run([args.program, "--emit-config", f"k0-{m}x{n}-256-mfma32", "--output", named], check=True)
        require_equal_bytes(named.read_bytes(), selected.read_bytes(), f"gfx950 Origami {m}x{n} catalog index")
        assemble(args, selected, selected.with_suffix(".o"))

    rejected = work / "invalid-origami.s"
    for index, edited, reason in (
        (301, yaml.replace("MIWaveTile: [3, 4]", "MIWaveTile: [4, 3]"), b"Unsupported K0 MIWaveTile"),
        (301, yaml.replace("MacroTile1: 128", "MacroTile1: 192"), b"Unsupported K0 YAML macro tile"),
        (302, yaml.replace("MacroTile0: 160", "MacroTile0: 288"), b"Unsupported K0 YAML macro tile"),
        (303, yaml.replace("SolutionIndex: 303", "SolutionIndex: 303\n  StreamK: 5"), b"require StreamK: 0"),
    ):
        catalog.write_text(edited)
        run = subprocess.run([*select, "--output", rejected, "--solution-index", str(index)], capture_output=True)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"Origami catalog did not reject {index} with {reason!r}: {run.stderr!r}")


def verify_hhs_catalog(args, work):
    catalog = work / "hhs.yaml"
    named = work / "hhs-named.s"
    subprocess.run([args.program, "--emit-config", "k0", "--output", named, "--cd-format", "f16"], check=True)
    inherited = HHS_CATALOG.replace("GlobalSplitU: 0", "GlobalSplitU: 1").replace(
        "  GlobalSplitU: 1\n  MacroTile0:", "  MacroTile0:")
    for case, yaml in (("override", HHS_CATALOG), ("inherited", inherited)):
        catalog.write_text(yaml)
        generated = work / f"hhs-{case}.s"
        subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", generated], check=True)
        require_equal_bytes(named.read_bytes(), generated.read_bytes(), f"direct FP16 C/D {case}")
        assemble(args, generated, generated.with_suffix(".o"))

    rejected = work / "invalid-hhs.s"
    for yaml, diagnostic in (
        (inherited.replace("  MacroTile0:", "  GlobalSplitU: 2\n  MacroTile0:"), b"require GlobalSplitU: 1"),
        (HHS_CATALOG.replace("  GlobalSplitU: 1\n", ""), b"require GlobalSplitU: 1"),
        (HHS_CATALOG.replace("DestDataType: 4", "DestDataType: 4\n  DataTypeC: 0"), b"matching FP32, FP16 or BF16 C/D"),
    ):
        catalog.write_text(yaml)
        result = subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", rejected], capture_output=True)
        if result.returncode == 0 or result.stdout or rejected.exists() or diagnostic not in result.stderr:
            raise ValueError(f"invalid HHS catalog was not rejected with {diagnostic!r}")


def verify_bf16_catalog(args, work):
    catalog = work / "bf16.yaml"
    fixtures = (
        ("bf16-input", 7, 0, ("--ab-format", "bf16"), "bf16", "f32"),
        ("bf16-output", 4, 7, ("--cd-format", "bf16"), "f16", "bf16"),
        ("bf16-input-output", 7, 7, ("--ab-format", "bf16", "--cd-format", "bf16"), "bf16", "bf16"),
    )
    command = [args.program, "--emit-k0-yaml", catalog, "--output"]
    for label, data_type, destination_type, options, ab, cd in fixtures:
        yaml = HHS_CATALOG.replace("  DataType: 4", f"  DataType: {data_type}").replace(
            "  DestDataType: 4", f"  DestDataType: {destination_type}")
        catalog.write_text(yaml)
        output = work / f"{label}-catalog.s"
        named = work / f"{label}-named.s"
        subprocess.run([*command, output], check=True)
        subprocess.run([args.program, "--emit-config", "k0", "--output", named, *options], check=True)
        require_equal_bytes(named.read_bytes(), output.read_bytes(), label)
        assemble(args, output, output.with_suffix(".o"))
        inspect = [args.program, "--inspect-k0-yaml", catalog]
        row, = json.loads(subprocess.check_output(inspect))["solutions"]
        if (row["status"], row["ab_format"], row["cd_format"]) != ("accepted", ab, cd):
            raise ValueError(f"inspection did not select {ab} A/B and {cd} C/D")
    bbs = HHS_CATALOG.replace("  DataType: 4", "  DataType: 7").replace("  DestDataType: 4", "  DestDataType: 7")
    cases = (
        (bbs.replace("  GlobalSplitU: 1", "  GlobalSplitU: 2"), b"require GlobalSplitU: 1"),
        (bbs.replace("  GlobalSplitU: 1", "  GlobalSplitU: 1\n  StreamK: 3"), b"require StreamK: 0"),
        (bbs.replace("  DataType: 7", "  DataType: 7\n  DataTypeA: 4"), b"requires matching FP16 or BF16 A/B"),
        (bbs.replace("  DestDataType: 7", "  DestDataType: 7\n  DataTypeC: 4"), b"matching FP32, FP16 or BF16 C/D"),
    )
    for invalid, diagnostic in cases:
        catalog.write_text(invalid)
        output = work / "invalid-bf16-catalog.s"
        result = subprocess.run([*command, output], capture_output=True)
        if result.returncode == 0 or result.stdout or output.exists() or diagnostic not in result.stderr:
            raise ValueError(f"invalid BF16 catalog was not rejected with {diagnostic!r}")


def verify_catalog_inspection(args, work):
    catalog = work / "inspect.yaml"
    catalog.write_text(K0_CATALOG + """\
- SolutionIndex: 900
  MacroTile0: 256
  MacroTile1: 128
  DepthU: 32
  WorkGroup: [32, 16, 1]
  MIWaveTile: [4, 4]
  MIWaveGroup: [4, 2]
  NumThreads: 512
- SolutionIndex: 901
- SolutionIndex: 901
""")
    files = sorted(work.iterdir())
    contents = catalog.read_bytes()
    cmd = [args.program, "--inspect-k0-yaml", catalog]
    env = dict(os.environ, PATH="")
    first = subprocess.check_output(cmd, env=env)
    require_equal_bytes(first, subprocess.check_output(cmd, env=env), "repeat catalog inspection")
    if sorted(work.iterdir()) != files or catalog.read_bytes() != contents:
        raise ValueError("catalog inspection changed files")
    report = json.loads(first)
    if report["version"] != 1 or report["architecture"] != "gfx950":
        raise ValueError("catalog inspection did not identify the expected schema or architecture")
    summary = report["summary"]
    accepted = [row for row in report["solutions"] if row["status"] == "accepted"]
    if ([row["solution_index"] for row in accepted] != [54, 55, 62] or
            [row["configuration_index"] for row in accepted] != [5, 4, 3] or
            [row["configuration"] for row in accepted] != [
                "k0-64x64-256-mfma32", "k0-64x32-256-mfma32", "k0-32x64-256-mfma32"] or
            summary["accepted"] != 3 or summary["rejected"] != 4 or
            summary["by_capability"] != {"f32 C/D, A contiguous along K, B contiguous along N": 3} or
            summary["rejection_reasons"]["Duplicate SolutionIndex"] != 2):
        raise ValueError("catalog inspection reports the wrong requests or summary counts")
    wide = next(row for row in report["solutions"] if row["solution_index"] == 900)
    if (wide["status"] != "rejected" or wide["stage"] != "request-validation" or
            "require direct128" not in wide["reason"] or wide["configuration"] != "k0-256x128-512-mfma32"):
        raise ValueError("catalog inspection accepted an unsupported staging configuration")
    absent = work / "unsupported-generate.s"
    run = subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", absent,
                          "--solution-index", "900"], capture_output=True)
    if run.returncode == 0 or absent.exists() or wide["reason"].encode() not in run.stderr:
        raise ValueError("inspection and emission disagree on the staging restriction")


def run_checks(args, work):
    baseline = work / "default.s"
    subprocess.run([args.program, "--emit-config", "k0", "--output", baseline], check=True)
    symbol = re.search(r"^\s*\.amdhsa_kernel\s+(\S+)", args.reference.read_text(), re.M)[1]
    solution = work / "solution.yaml"
    outputs = set()
    for mode in range(3):
        case = work / f"mode-{mode}"
        case.mkdir()
        solution.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
        assembly = subprocess.check_output([args.probe, solution])
        source = case / "kernel.s"
        source.write_bytes(assembly)
        published = case / "published.s"
        command = [args.program, "--emit-k0-yaml", solution, "--output", published]
        subprocess.run(command, check=True, env=dict(os.environ, PATH=""))
        require_equal_bytes(assembly, published.read_bytes(), f"prefetch {mode} published assembly")
        refused = subprocess.run(command, capture_output=True)
        if refused.returncode != 2 or b"Refusing to overwrite" not in refused.stderr:
            raise ValueError("YAML generation accepted an occupied output path")
        require_equal_bytes(assembly, published.read_bytes(), "output preserved after rejection")
        instructions = assembly.decode()
        scalar_path = scalar_staging_assembly(instructions) if args.k0_wide_staging else instructions
        verify_prefetch(mode, scalar_path, carried_copies=args.k0_wide_staging,
                        backend_opt_level=args.backend_opt_level)
        if args.k0_wide_staging:
            verify_wide_staging(instructions, mode, operand=args.k0_wide_operand)
        abi = verify_abi(args, source, args.reference, symbol, 256, case)
        if ".amdhsa_group_segment_fixed_size 12672" not in instructions:
            raise ValueError(f"prefetch {mode}: changed the K0 LDS allocation")
        repeated = case / "repeated.s"
        repeated.write_bytes(subprocess.check_output([args.probe, solution]))
        require_equal_bytes(assembly, repeated.read_bytes(), f"prefetch {mode} assembly")
        assemble(args, repeated, repeated.with_suffix(".o"))
        require_equal_bytes(source.with_suffix(".o").read_bytes(), repeated.with_suffix(".o").read_bytes(),
                            f"prefetch {mode} object")
        print(f"PrefetchGlobalRead {mode}: deterministic assembly and object, VGPR/SGPR/AGPR {abi}")
        outputs.add(assembly)
    if len(outputs) != 3:
        raise ValueError("changing the prefetch field must change the emitted kernel")
    require_equal_bytes(baseline.read_bytes(), (work / "mode-1" / "kernel.s").read_bytes(),
                        "explicit one-block prefetch and existing generator")
    verify_indexed_catalog(args, work, baseline)
    verify_hhs_catalog(args, work)
    verify_bf16_catalog(args, work)
    verify_catalog_inspection(args, work)

    for old, new, diagnostic in (
        ("PrefetchGlobalRead: 1", "PrefetchGlobalRead: 3", b"Unsupported K0 PrefetchGlobalRead"),
        ("  PrefetchGlobalRead: 1\n", "", b"PrefetchGlobalRead"),
        ("DepthU: 32", "DepthU: 96", b"Unsupported K0 depth_u"),
    ):
        solution.write_text(K0_YAML.replace(old, new))
        result = subprocess.run([args.probe, solution], capture_output=True)
        if result.returncode == 0 or result.stdout or diagnostic not in result.stderr:
            raise ValueError(f"invalid YAML input {new!r} was not diagnosed without output")
        published = work / "invalid.s"
        result = subprocess.run([args.program, "--emit-k0-yaml", solution, "--output", published],
                                capture_output=True)
        if result.returncode == 0 or published.exists() or diagnostic not in result.stderr:
            raise ValueError(f"invalid YAML input {new!r} reached the application output")


def verify_cdna_pair(args, source, repeated, expected, argument_bytes, lds_bytes, *, target="gfx90a",
                     ab_type="f16", matrix_opcode=None, require_spill_free=False):
    symbol = expected["kernel"]["name"]
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    descriptor_fields = {"arguments": argument_bytes, "lds": lds_bytes, "user_sgprs": 16 if target == "gfx90a" else 13,
                         "workgroup_x": 1, "workgroup_y": 1, "workgroup_z": 1,
                         "workitem_id": 0, "kernarg_pointer": 1, "wave32": 0,
                         "preload_length": 10 if target == "gfx90a" else 11, "preload_offset": 0}
    assembly = source.read_bytes()
    require_equal_bytes(assembly, repeated.read_bytes(), f"{target} repeat assembly")
    obj, repeated_object = source.with_suffix(".o"), repeated.with_suffix(".o")
    inspection = assemble(args, source, obj, target=target)
    assemble(args, repeated, repeated_object, target=target)
    require_equal_bytes(obj.read_bytes(), repeated_object.read_bytes(), f"{target} repeat ELF")
    observed = metadata_contract(inspection)
    if (observed["args"] != expected["args"] or observed["version"] != expected["version"]
            or any(observed["kernel"][name] != expected["kernel"][name] for name in fields)):
        raise ValueError(f"{target} changed the host argument layout or dispatch dimensions")
    if require_spill_free and any(int(observed["kernel"][name]) for name in
                                  ("vgpr_spill_count", "sgpr_spill_count", "private_segment_fixed_size")):
        raise ValueError(f"{target} allocated spills or private scratch for {symbol}")
    verify_object(inspection, symbol, target=target)
    descriptor = kernel_descriptor(inspection)
    for name, value in descriptor_fields.items():
        if value is not None and descriptor[name] != value:
            raise ValueError(f"{target} descriptor {name} is {descriptor[name]}, expected {value}")
    instruction = (rb"v_mfma_f32_16x16x16_?f16 " if ab_type == "f16"
                   else rb"v_mfma_f32_16x16x16_?bf16_1k ")
    if not re.search(matrix_opcode or instruction, assembly):
        raise ValueError(f"No {target} {ab_type} matrix instruction")
    return assembly


def verify_early_publish(assembly, *, alternating=False):
    # The first two loads feed LDS while the last two remain outstanding.
    relevant = re.findall(
        r"(?m)^\s*(global_load_dwordx2|global_load_ushort|global_load_dword|"
        r"ds_write(?:2(?:st64)?)?_b64|ds_write_b128|"
        r"v_mfma_f32_16x16x16f16|s_waitcnt vmcnt\(\d+\))(?=\s|$)", assembly)
    paired_stores = {"ds_write2_b64", "ds_write2st64_b64", "ds_write_b128"}
    relevant = [op for instruction in relevant for op in
                (("ds_write_b64", "ds_write_b64") if instruction in paired_stores else (instruction,))]
    partial = ["s_waitcnt vmcnt(3)", "ds_write_b64", "s_waitcnt vmcnt(2)", "ds_write_b64"]
    prologue = ["global_load_dwordx2"] * 4 + partial

    def occurrences(sequence):
        return sum(relevant[i:i + len(sequence)] == sequence for i in range(len(relevant)))

    if not occurrences(prologue):
        raise ValueError("gfx90a early LDS publication is missing partial prologue waits")
    if alternating:
        if occurrences(["global_load_dwordx2"] * 2 + partial) < 2:
            raise ValueError("gfx90a alternating publication is missing partial waits after the younger reads")
        return
    # The assembler can lay out the two drain-path stores before the shared MFMA.
    if not any(occurrences(["global_load_dwordx2"] * 2 + ["ds_write_b64"] * stores
                        + ["v_mfma_f32_16x16x16f16"]) for stores in (2, 4)):
        raise ValueError("gfx90a early LDS publication is missing steady-loop overlap")


def verify_gfx90a_catalog_target(args, work, env):
    catalog = work / "gfx90a-catalog.yaml"
    yaml = (K0_YAML.replace("gfx950", "gfx90a").replace("PrefetchGlobalRead: 1", "PrefetchGlobalRead: 2")
            .replace("Solutions:", "DefaultSolution:\n  ISA: [9, 0, 10]\n  StreamK: 3\nSolutions:")
            .replace("SolutionIndex: 0", "SolutionIndex: 0\n  StreamK: 0"))
    catalog.write_text(yaml)
    command = [args.program, "--emit-k0-yaml", catalog]
    native = work / "catalog-native.s"
    subprocess.run([*command, "--output", native], check=True, env=env)
    require_equal_bytes((work / "first-2.s").read_bytes(), native.read_bytes(), "native gfx90a catalog target")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], env=env))
    if report["architecture"] != "gfx90a" or report["solutions"][0]["status"] != "accepted":
        raise ValueError("inspection did not use the gfx90a catalog target")

    retargeted, named = work / "catalog-retargeted.s", work / "named-gfx950.s"
    subprocess.run([*command, "--target", "gfx950", "--output", retargeted], check=True, env=env)
    subprocess.run([args.program, "--emit-config", "k0", "--output", named, "--prefetch", "2"],
                   check=True, env=env)
    require_equal_bytes(named.read_bytes(), retargeted.read_bytes(), "explicit override of gfx90a catalog target")

    rejected = work / "invalid-gfx90a-catalog.s"
    for invalid, target, reason in (
        (yaml.replace("[9, 0, 10]", "[9, 4, 2]"), "gfx942", b"ISA does not match ArchitectureName gfx90a"),
        (yaml.replace("  StreamK: 0\n", ""), "gfx950", b"require StreamK: 0"),
    ):
        catalog.write_text(invalid)
        run = subprocess.run([*command, "--target", target, "--output", rejected], env=env, capture_output=True)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"catalog target override bypassed source validation {reason!r}")


def verify_gfx942_catalog_target(args, work, env, expected):
    catalog = work / "gfx942-catalog.yaml"
    yaml = (HHS_CATALOG.replace("gfx950", "gfx942").replace("[1, 3, 2]", "[3, 1, 2]")
            .replace("PrefetchGlobalRead: 1", "PrefetchGlobalRead: 2")
            .replace("DefaultSolution:", "DefaultSolution:\n  ISA: [9, 4, 2]\n  StreamK: 0")
            .replace("SolutionIndex: 0", "SolutionIndex: 83"))
    catalog.write_text(yaml)
    source, named = work / "gfx942-catalog.s", work / "gfx942-named.s"
    command = [args.program, "--emit-k0-yaml", catalog, "--output"]
    subprocess.run([*command, source, "--solution-index", "83"], check=True, env=env)
    subprocess.run([args.program, "--emit-config", "k0", "--target", "gfx942", "--output", named,
                    "--prefetch", "2", "--operand-layout", "b-k", "--cd-format", "f16"], check=True, env=env)
    verify_cdna_pair(args, source, named, expected, 176, 12672, target="gfx942")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], env=env))
    row = report["solutions"][0]
    if (report["architecture"] != "gfx942" or row["status"] != "accepted" or row["solution_index"] != 83 or
            row["cd_format"] != "f16" or row["b_contiguous_axis"] != "K"):
        raise ValueError("inspection did not preserve gfx942 B layout and direct FP16 C/D")

    catalog.write_text(yaml.replace("SolutionIndex: 83", "SolutionIndex: 83\n  StreamK: 3"))
    rejected = work / "invalid-gfx942-catalog.s"
    run = subprocess.run([*command, rejected, "--solution-index", "83"], env=env, capture_output=True)
    if run.returncode == 0 or rejected.exists() or b"require StreamK: 0" not in run.stderr:
        raise ValueError("catalog reader accepted a gfx942 StreamK solution")


def verify_gfx942_deep_tiles(args, work, expected, env):
    base = (HHS_CATALOG.replace("gfx950", "gfx942")
            .replace("PrefetchGlobalRead: 1", "PrefetchGlobalRead: 2")
            .replace("DefaultSolution:", "DefaultSolution:\n  ISA: [9, 4, 2]\n  StreamK: 0"))
    fields = [{**argument, "value_type": "f16"} if argument["name"] in ("C", "D") else argument
              for argument in expected["args"]]
    metadata = {**expected, "args": fields}
    catalog = work / "gfx942-deep-tile.yaml"
    command = [args.program, "--emit-k0-yaml", catalog, "--output"]
    for rows, columns, depth, lds in ((128, 96, 64, 64000), (64, 64, 128, 65536)):
        fixture = (base.replace("MacroTile0: 32", f"MacroTile0: {rows}")
                   .replace("MacroTile1: 32", f"MacroTile1: {columns}")
                   .replace("DepthU: 32", f"DepthU: {depth}")
                   + f"  MIWaveTile: [{rows // 32}, {columns // 32}]\n  MIWaveGroup: [2, 2]\n")
        catalog.write_text(fixture)
        source, named = work / f"deep-{depth}.s", work / f"deep-{depth}-named.s"
        subprocess.run([*command, source], check=True, env=env)
        subprocess.run([args.program, "--emit-config", f"k0-{rows}x{columns}-256-mfma16-depth{depth}",
                        "--target", "gfx942", "--output", named, "--cd-format", "f16"], check=True, env=env)
        verify_cdna_pair(args, source, named, metadata, 176, lds, target="gfx942")

    catalog.write_text(fixture.replace("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"))
    rejected = work / "gfx942-deep-unsupported.s"
    run = subprocess.run([*command, rejected], capture_output=True, env=env)
    if run.returncode == 0 or rejected.exists() or b"require PrefetchGlobalRead: 2" not in run.stderr:
        raise ValueError("gfx942 deep tile catalog accepted an unsupported prefetch mode")


GFX942_HHS_HEADER = """\
ArchitectureName: gfx942
LibraryType: Equality
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 4
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [3, 1, 2]
  Batched: true
  StridedBatched: true
  SupportUserArgs: true
  HighPrecisionAccumulate: true
  UseBeta: true
  UseBias: 1
  BiasSrc: D
  BiasDataTypeList: [0, 4]
  Activation: true
  ActivationType: hipblaslt_all
  UseScaleAlphaVec: 1
"""

GFX942_HHS_DEPTH128 = GFX942_HHS_HEADER + """\
DefaultSolution:
  ISA: [9, 4, 2]
  GlobalSplitU: 1
  LocalSplitU: 1
  StreamK: 0
  GlobalSplitUAlgorithm: MultipleBuffer
  _GlobalAccumulation: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: true
  WorkGroupMapping: 8
  WorkGroupMappingXCC: 1
  WorkGroupMappingXCCGroup: -1
  StaggerU: 8
  StaggerUStride: 256
  StaggerUMapping: 1
  AssertFree0ElementMultiple: 1
  AssertFree1ElementMultiple: 1
  AssertSummationElementMultiple: 1
  ActivationFused: true
Solutions:
- SolutionIndex: 13
  MacroTile0: 64
  MacroTile1: 32
  DepthU: 128
  WavefrontSize: 64
  PrefetchGlobalRead: 2
  WorkGroup: [32, 8, 1]
  NumThreads: 256
  MIWaveTile: [2, 1]
  MIWaveGroup: [2, 2]
  MatrixInstruction: [16, 16, 16, 1]
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  SourceSwap: true
  GlobalWriteVectorWidth: 2
  InternalSupportParams:
    SupportCustomStaggerU: true
    SupportCustomWGM: true
    SupportUserGSU: true
    UseUniversalArgs: true
"""


def verify_gfx942_hhs_depth128(args, work, expected, env):
    path = work / "gfx942-64x32-depth128.yaml"
    path.write_text(GFX942_HHS_DEPTH128)
    config = "k0-64x32-256-mfma16-depth128"
    emit = [args.program, "--emit-k0-yaml", path]
    named = [args.program, "--emit-config", config, "--target", "gfx942"]
    source, named_output = work / f"{config}-source.s", work / f"{config}-named.s"
    abi = ["--launch-abi", "standalone-v3-176"]
    index = ["--solution-index", "13"]
    subprocess.run([*emit, "--output", source, *index, *abi], check=True, env=env)
    subprocess.run([*named, "--output", named_output], check=True, env=env)
    fields = [{**arg, "value_type": "f16"} if arg["name"] in ("A", "B", "C", "D") else arg
              for arg in expected["args"]]
    verify_cdna_pair(args, source, named_output, {**expected, "args": fields},
                     176, 59392, target="gfx942")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", path], env=env))
    row, = report["solutions"]
    if (row["configuration"], row["status"], row["launch_abi"], row["kernarg_bytes"],
        row["argument_fields"], row["requires_explicit_launch_abi"]) != (
            config, "accepted", "standalone-v3-176", 176, 33, True):
        raise ValueError("gfx942 64x32 DepthU128 catalog lost the verified v3 launch layout")

    rejected = work / f"{config}-rejected.s"
    for options in ([], ["--launch-abi", "standalone-v3-136"], ["--launch-abi", "standalone-v3-192"]):
        run = subprocess.run([*emit, "--output", rejected, *index, *options], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or b"requires --launch-abi standalone-v3-176" not in run.stderr:
            raise ValueError("gfx942 64x32 DepthU128 accepted the wrong launch schema")
    for options in (["--operand-layout", "a-free"], ["--cd-format", "bf16"], ["--prefetch", "1"]):
        run = subprocess.run([*named, "--output", rejected, *options], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or b"FP16 A/B/C/D, A-K/B-K operands and prefetch 2" not in run.stderr:
            raise ValueError(f"gfx942 HHS named configuration accepted {options}")
    for old, new, reason in (
        ("UseBias: 1", "UseBias: 0", b"requires the v3 alpha-scale"),
        ("BiasSrc: D", "BiasSrc: A", b"requires the v3 alpha-scale"),
        ("UseUniversalArgs: true", "UseUniversalArgs: false", b"requires the v3 mapping and stagger"),
        ("UseUniversalArgs: true", "UseUniversalArgs: true\n    KernArgsVersion: 2", b"requires the v3 mapping and stagger"),
        ("UseUniversalArgs: true", "UseUniversalArgs: true\n    UseSFC: true", b"requires the v3 mapping and stagger"),
        ("SourceSwap: true", "SourceSwap: false", b"requires the verified ordinary HHS source schedule"),
        ("StaggerUStride: 256", "StaggerUStride: 1024", b"mapping and stagger profile is unverified"),
    ):
        path.write_text(GFX942_HHS_DEPTH128.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected, *index, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 64x32 DepthU128 accepted {new!r} with {run.stderr!r}")


    config = "k0-32x64-256-mfma16-depth128"
    source, named_output = work / f"{config}-source.s", work / f"{config}-named.s"
    subprocess.run([args.program, "--emit-config", config, "--target", "gfx942", "--output", named_output],
                   check=True, env=env)
    base = (GFX942_HHS_DEPTH128.replace("MacroTile0: 64", "MacroTile0: 32")
            .replace("MacroTile1: 32", "MacroTile1: 64")
            .replace("WorkGroup: [32, 8, 1]", "WorkGroup: [16, 16, 1]")
            .replace("MIWaveGroup: [2, 2]", "MIWaveGroup: [1, 4]"))
    staggered = base.replace("StaggerUStride: 256", "StaggerUStride: 512\n  _staggerStrideShift: 1")
    zero_stagger = (base.replace("StaggerU: 8", "StaggerU: 0")
                    .replace("StaggerUStride: 256", "StaggerUStride: 0")
                    .replace("StaggerUMapping: 1", "StaggerUMapping: 0"))
    striped = (zero_stagger.replace("WorkGroupMapping: 8", "WorkGroupMapping: 1")
               .replace("WorkGroupMappingXCC: 1", "WorkGroupMappingXCC: 8")
               .replace("WorkGroupMappingXCCGroup: -1", "WorkGroupMappingXCCGroup: 304"))
    coalesced = (staggered.replace("GlobalSplitUCoalesced: false", "GlobalSplitUCoalesced: true")
                 .replace("StaggerUMapping: 1", "StaggerUMapping: 0"))
    for fixture in (striped, coalesced):
        path.write_text(fixture)
        if source.exists():
            source.unlink()
        subprocess.run([*emit, "--output", source, *index, *abi], check=True, env=env)
        verify_cdna_pair(args, source, named_output, {**expected, "args": fields},
                         176, 59904, target="gfx942")
        row, = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", path], env=env))["solutions"]
        if (row["configuration"], row["status"], row["launch_abi"]) != (config, "accepted", "standalone-v3-176"):
            raise ValueError("gfx942 32x64 DepthU128 did not select the verified 1x4 wave configuration")
    for unverified in (striped.replace("WorkGroupMappingXCCGroup: 304", "WorkGroupMappingXCCGroup: 303"),
                       coalesced.replace("_staggerStrideShift: 1", "_staggerStrideShift: 0"),
                       coalesced.replace("MIWaveGroup: [1, 4]", "MIWaveGroup: [2, 2]")):
        path.write_text(unverified)
        run = subprocess.run([*emit, "--output", rejected, *index, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists():
            raise ValueError("gfx942 32x64 DepthU128 accepted unverified mapping or wave geometry")


GFX942_HHS_NARROW_SPLIT = GFX942_HHS_HEADER + """\
DefaultSolution:
  ISA: [9, 4, 2]
  GlobalSplitU: 2
  LocalSplitU: 1
  StreamK: 0
  GlobalSplitUAlgorithm: MultipleBuffer
  _GlobalAccumulation: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  WorkGroupMapping: 1
  WorkGroupMappingXCC: 32
  WorkGroupMappingXCCGroup: 0
  StaggerU: 4
  StaggerUStride: 512
  StaggerUMapping: 1
  _staggerStrideShift: 2
  AssertFree0ElementMultiple: 1
  AssertFree1ElementMultiple: 1
  AssertSummationElementMultiple: 1
  ActivationFused: true
Solutions:
- SolutionIndex: 327
  MacroTile0: 96
  MacroTile1: 128
  DepthU: 64
  WavefrontSize: 64
  PrefetchGlobalRead: 2
  WorkGroup: [32, 8, 1]
  NumThreads: 256
  MIWaveTile: [3, 4]
  MIWaveGroup: [2, 2]
  MatrixInstruction: [16, 16, 16, 1]
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  SourceSwap: true
  GlobalWriteVectorWidth: 1
  InternalSupportParams:
    SupportCustomStaggerU: true
    SupportCustomWGM: true
    SupportUserGSU: true
    UseUniversalArgs: true
"""


def verify_gfx942_narrow_split(args, work, expected, env):
    path = work / "gfx942-hhs-split.yaml"
    path.write_text(GFX942_HHS_NARROW_SPLIT)
    config = "k0-96x128-256-mfma16-depth64"
    source, named = work / "gfx942-hhs-split.s", work / "gfx942-hhs-split-named.s"
    split = ["--narrow-split-workspace", "2"]
    emit = [args.program, "--emit-k0-yaml", path]
    index = ["--solution-index", "327"]
    subprocess.run([*emit, "--output", source, *index, *split], check=True, env=env)
    subprocess.run([args.program, "--emit-config", config, "--target", "gfx942", "--output", named,
                    "--operand-layout", "b-k", "--cd-format", "f16", *split], check=True, env=env)
    fields = [{**arg, "value_type": "f16"} if arg["name"] in {"A", "B", "C", "D"} else arg
              for arg in expected["args"]]
    verify_cdna_pair(args, source, named, {**expected, "args": fields},
                     176, 64256, target="gfx942")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", path, *split], env=env))
    row, = report["solutions"]
    if (row["configuration"], row["status"], row["workspace_planes"],
        row["workspace_element_type"], row["requires_conversion"]) != (config, "accepted", 2, "f32", True):
        raise ValueError("gfx942 row 327 lost the two-plane FP32 workspace contract")

    rejected = work / "gfx942-hhs-split-rejected.s"
    for command, reason in (
        ([*emit, "--output", rejected, *index], b"require GlobalSplitU: 1"),
        ([*emit, "--target", "gfx90a", "--output", rejected, *index, *split],
         b"output target matching ArchitectureName"),
    ):
        run = subprocess.run(command, capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 row 327 did not reject {command[3:]} with {reason!r}: {run.stderr!r}")
    for old, new, reason in (
        ("GlobalSplitUCoalesced: false", "GlobalSplitUCoalesced: true", b"non-coalesced"),
        ("WorkGroupMappingXCC: 32", "WorkGroupMappingXCC: 4", b"mapping and stagger profile"),
        ("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0", b"requires the v3 alpha-scale"),
        ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1", b"PrefetchGlobalRead: 2"),
    ):
        path.write_text(GFX942_HHS_NARROW_SPLIT.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected, *index, *split], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 row 327 accepted {new!r} with {run.stderr!r}")


def compact_hhs_fixture(fixture):
    return (fixture.replace("UseBias: 1", "UseBias: 0")
            .replace("BiasDataTypeList: [0, 4]", "BiasDataTypeList: []")
            .replace("Activation: true", "Activation: false")
            .replace("ActivationType: hipblaslt_all", "ActivationType: none")
            .replace("UseScaleAlphaVec: 1", "UseScaleAlphaVec: 0"))


def verify_gfx942_compact_narrow_split(args, work, expected, env):
    fixture = compact_hhs_fixture(GFX942_HHS_NARROW_SPLIT.replace("SolutionIndex: 327", "SolutionIndex: 119"))
    path = work / "gfx942-hhs-compact-split.yaml"
    path.write_text(fixture)
    split = ["--narrow-split-workspace", "2"]
    abi = ["--launch-abi", "standalone-v3-136"]
    command = [args.program, "--emit-k0-yaml", path, "--output"]
    options = ["--solution-index", "119", *split]
    source, repeated = work / "gfx942-hhs-compact-split.s", work / "gfx942-hhs-compact-split-repeat.s"
    for output in (source, repeated):
        subprocess.run([*command, output, *options, *abi], check=True, env=env)

    metadata = alpha_beta_metadata(expected, hhs=True)
    if len(metadata["args"]) != 26:
        raise ValueError("gfx942 compact HHS split reference must contain 26 argument fields")
    verify_cdna_pair(args, source, repeated, metadata, 136, 64256, target="gfx942")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", path, *split], env=env))
    row, = report["solutions"]
    if (row["status"], row["launch_abi"], row["kernarg_bytes"], row["argument_fields"],
        row["workspace_planes"], row["workspace_element_type"], row["requires_conversion"]) != (
            "accepted", "standalone-v3-136", 136, 26, 2, "f32", True):
        raise ValueError("gfx942 row 119 lost its compact argument or workspace contract")

    rejected = work / "gfx942-hhs-compact-split-rejected.s"
    for flags, reason in (
        ([], b"requires --launch-abi standalone-v3-136"),
        (["--launch-abi", "standalone-v3-176"], b"standalone-v3-136 with split-workspace"),
    ):
        run = subprocess.run([*command, rejected, *options, *flags], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 row 119 accepted the wrong launch ABI {flags}: {run.stderr!r}")
    for old, new, reason in (
        ("UseBias: 0", "UseBias: 1", b"requires the v3 alpha-scale"),
        ("WorkGroupMappingXCC: 32", "WorkGroupMappingXCC: 8", b"mapping and stagger profile"),
    ):
        path.write_text(fixture.replace(old, new, 1))
        run = subprocess.run([*command, rejected, *options, *abi], capture_output=True, env=env)
        if run.returncode == 0 or rejected.exists() or reason not in run.stderr:
            raise ValueError(f"gfx942 row 119 accepted an unverified source field {new}: {run.stderr!r}")


def verify_gfx942_four_workspace_planes(args, work, expected, env):
    fixture = (GFX942_HHS_NARROW_SPLIT.replace("GlobalSplitU: 2", "GlobalSplitU: 4")
               .replace("GlobalSplitUWorkGroupMappingRoundRobin: false",
                        "GlobalSplitUWorkGroupMappingRoundRobin: true")
               .replace("WorkGroupMapping: 1", "WorkGroupMapping: 8")
               .replace("WorkGroupMappingXCC: 32", "WorkGroupMappingXCC: 1")
               .replace("WorkGroupMappingXCCGroup: 0", "WorkGroupMappingXCCGroup: -1")
               .replace("StaggerU: 4", "StaggerU: 64")
               .replace("MacroTile0: 96", "MacroTile0: 128")
               .replace("MIWaveTile: [3, 4]", "MIWaveTile: [4, 4]")
               .replace("  GlobalWriteVectorWidth: 1",
                        "  GlobalWriteVectorWidth: 4\n  StoreVectorWidth: 4\n  VectorWidthA: 4\n  VectorWidthB: 4"))
    path = work / "gfx942-four-workspace-planes.yaml"
    split = ["--narrow-split-workspace", "4"]
    for row, uid, size in ((303, "0uR2vpka1qgE", 176), (95, "0uR2vpl0tAqV", 136), (32, "0uR2vpfNfhVx", 136)):
        bbs = row == 32
        source = fixture if row == 303 else compact_hhs_fixture(fixture)
        if bbs:
            source = (source.replace("DataType: 4", "DataType: 7")
                      .replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
                      .replace("TransposeA: true", "TransposeA: false")
                      .replace("GlobalSplitUWorkGroupMappingRoundRobin: true",
                               "GlobalSplitUWorkGroupMappingRoundRobin: false")
                      .replace("WorkGroupMapping: 8", "WorkGroupMapping: 6")
                      .replace("WorkGroupMappingXCC: 1", "WorkGroupMappingXCC: 8")
                      .replace("WorkGroupMappingXCCGroup: -1", "WorkGroupMappingXCCGroup: 304")
                      .replace("StaggerU: 64", "StaggerU: 16")
                      .replace("StaggerUStride: 512", "StaggerUStride: 128")
                      .replace("StaggerUMapping: 1", "StaggerUMapping: 0")
                      .replace("_staggerStrideShift: 2", "_staggerStrideShift: 0"))
        source = source.replace("SolutionIndex: 327", f"SolutionIndex: {row}\n  SolutionUID: {uid}")
        path.write_text(source)
        abi = f"standalone-v3-{size}"
        index = ["--solution-index", str(row)]
        first, repeat = (work / f"gfx942-four-{row}-{stage}.s" for stage in ("first", "repeat"))
        command = [args.program, "--emit-k0-yaml", path, "--output"]
        for output in (first, repeat):
            subprocess.run([*command, output, *index, *split, "--launch-abi", abi], check=True, env=env)
        metadata = dict(alpha_beta_metadata(expected, hhs=True) if size == 136 else expected)
        dtype = "bf16" if bbs else "f16"
        metadata["args"] = [
            {**arg, "value_type": dtype} if arg["name"] in {"A", "B", "C", "D"} else arg
            for arg in metadata["args"]
        ]
        opcode = rb"v_mfma_f32_16x16x16_bf16 " if bbs else None
        verify_cdna_pair(args, first, repeat, metadata, size, 65536, target="gfx942",
                         ab_type=dtype, matrix_opcode=opcode)
        report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", path, *split], env=env))
        selected, = report["solutions"]
        order = "interleaved" if bbs else "round-robin"
        if (selected["launch_abi"], selected["status"], selected["workspace_planes"],
            selected["workspace_element_type"], selected["requires_conversion"], selected["workspace_workgroups"]) != (
                abi, "accepted", 4, "f32", True, order):
            raise ValueError(f"gfx942 row {row} lost the four-plane FP32 workspace contract")

        rejected = work / f"gfx942-four-{row}-rejected.s"
        wrong_abi = "standalone-v3-136" if row == 303 else "standalone-v3-176"
        for flags in ([*index, *split], [*split, "--launch-abi", abi],
                      [*index, *split, "--launch-abi", wrong_abi],
                      [*index, "--narrow-split-workspace", "2", "--launch-abi", abi]):
            result = subprocess.run([*command, rejected, *flags], capture_output=True, env=env)
            if result.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 row {row} accepted unverified selection {flags}")
        rr_key = "GlobalSplitUWorkGroupMappingRoundRobin"
        for old, new in (
            (uid, "unverified"),
            ("GlobalSplitU: 4", "GlobalSplitU: 2"),
            (f"{rr_key}: {'false' if bbs else 'true'}", f"{rr_key}: {'true' if bbs else 'false'}"),
            ("GlobalSplitUCoalesced: false", "GlobalSplitUCoalesced: true"),
            (f"WorkGroupMapping: {6 if bbs else 8}", "WorkGroupMapping: 1"),
            ("VectorWidthA: 4", "VectorWidthA: 2"),
            ("StoreVectorWidth: 4", "StoreVectorWidth: 1"),
        ):
            path.write_text(source.replace(old, new, 1))
            result = subprocess.run([*command, rejected, *index, *split, "--launch-abi", abi],
                                    capture_output=True, env=env)
            if result.returncode == 0 or rejected.exists():
                raise ValueError(f"gfx942 row {row} accepted unverified source field {new}")


def verify_gfx90a_narrow_split(args, work, expected, env):
    command = [args.program, "--emit-config", "k0", "--target", "gfx90a", "--output"]
    split = ["--operand-layout", "b-k", "--depth-u", "64", "--narrow-split-workspace", "2"]
    for dtype in ("f16", "bf16"):
        precision = ["--cd-format", dtype]
        if dtype == "bf16":
            precision += ["--ab-format", "bf16"]
        source, repeat = (work / f"{dtype}-split-{name}.s" for name in ("first", "repeat"))
        for output in (source, repeat):
            subprocess.run([*command, output, "--prefetch", "2", *split, *precision], check=True, env=env)
        fields = [{**arg, "value_type": dtype} if arg["name"] in {"A", "B", "C", "D"}
                  else arg for arg in expected["args"]]
        verify_cdna_pair(args, source, repeat, {**expected, "args": fields},
                         176, None, ab_type=dtype)
    rejected = work / "unsupported-narrow-split.s"
    result = subprocess.run([*command, rejected, "--prefetch", "1", *split, "--cd-format", "f16"],
                            capture_output=True, env=env)
    if result.returncode != 1 or rejected.exists() or b"Narrow split workspace requires gfx90a" not in result.stderr:
        raise ValueError("narrow split workspace accepted the unsupported PGR1 configuration")


def verify_gfx942_preshuffled_a(args, work, expected, env):
    command = [args.program, "--emit-config", "k0-32x16-mfma16-preshuffled-a", "--target"]
    source, repeated = work / "preshuffled-a.s", work / "preshuffled-a-repeat.s"
    for output in (source, repeated):
        subprocess.run([*command, "gfx942", "--output", output], check=True, env=env)
    metadata = {**expected, "kernel": {**expected["kernel"], "max_flat_workgroup_size": "128"}}
    verify_cdna_pair(args, source, repeated, metadata, 176, None, target="gfx942")

    fixture = """\
ArchitectureName: gfx942
ProblemType:
  OperationType: GEMM
  DataType: 4
  DestDataType: 0
  ComputeDataType: 0
  IndexAssignmentsA: [3, 0, 2]
  IndexAssignmentsB: [3, 1, 2]
  Batched: true
  StridedBatched: true
  SupportUserArgs: true
  SwizzleTensorA: true
  SwizzleTensorB: false
DefaultSolution:
  ISA: [9, 4, 2]
  GlobalSplitU: 1
  StreamK: 0
  WorkGroupMappingXCC: 8
  WorkGroupMappingXCCGroup: -1
Solutions:
- SolutionIndex: 0
  LocalSplitU: 1
  WorkGroupMapping: 6
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  MacroTile0: 32
  MacroTile1: 16
  DepthU: 64
  WavefrontSize: 64
  WorkGroup: [32, 4, 1]
  MatrixInstruction: [16, 16, 16, 1]
  MIWaveTile: [1, 1]
  MIWaveGroup: [2, 1]
  NumThreads: 128
  PrefetchGlobalRead: 2
"""
    catalog = work / "preshuffled-a.yaml"
    catalog.write_text(fixture)
    yaml_output = work / "preshuffled-a-catalog.s"
    emit = [args.program, "--emit-k0-yaml", catalog]
    subprocess.run([*emit, "--output", yaml_output], check=True, env=env)
    require_equal_bytes(source.read_bytes(), yaml_output.read_bytes(), "gfx942 preshuffled A catalog")
    report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], env=env))
    row, = report["solutions"]
    if (row["status"], row["a_storage"], row["b_storage"]) != ("accepted", "COL16_4R8", "strided"):
        raise ValueError("gfx942 catalog report omitted the preshuffled operand storage contract")
    rejected = work / "preshuffled-a-invalid-catalog.s"
    for old, new, diagnostic in (
        ("SwizzleTensorA: true", "SwizzleTensorA: false", b"Unsupported K0 YAML macro tile"),
        ("SwizzleTensorB: false", "SwizzleTensorB: true", b"Unsupported K0 ProblemType.SwizzleTensorB"),
        ("SupportUserArgs: true", "SupportUserArgs: false", b"SupportUserArgs"),
        ("GlobalSplitU: 1", "GlobalSplitU: -1", b"GSU 1"),
        ("StreamK: 0", "StreamK: 5", b"require StreamK: 0"),
        ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1", b"SwizzleTensorA requires PrefetchGlobalRead: 2"),
        ("MIWaveGroup: [2, 1]", "MIWaveGroup: [1, 2]", b"Unsupported K0 MIWaveGroup"),
        ("WorkGroupMapping: 6", "WorkGroupMapping: 1", b"WorkGroupMapping=6"),
        ("PackedC0IndicesX: [0]", "PackedC0IndicesX: [0, 2]", b"C axes [0] and [1]"),
        ("DestDataType: 0", "DestDataType: 4", b"FP32 C/D"),
    ):
        catalog.write_text(fixture.replace(old, new, 1))
        run = subprocess.run([*emit, "--output", rejected], capture_output=True, env=env)
        if run.returncode != 1 or rejected.exists() or diagnostic not in run.stderr:
            raise ValueError(f"preshuffled A catalog did not reject {new!r} with {diagnostic!r}: {run.stderr!r}")
    catalog.write_text(fixture)
    run = subprocess.run([*emit, "--target", "gfx950", "--output", rejected], capture_output=True, env=env)
    if run.returncode == 0 or rejected.exists():
        raise ValueError("preshuffled A catalog permitted an unsupported ISA override")

    rejected = work / "preshuffled-a-invalid-target.s"
    result = subprocess.run([*command, "gfx950", "--output", rejected], capture_output=True, env=env)
    if result.returncode == 0 or rejected.exists():
        raise ValueError("gfx950 accepted the gfx942 preshuffled A configuration")


def verify_gfx90a_split_catalog(args, work, env):
    catalog = work / "gfx90a-narrow-split.yaml"
    emit = [args.program, "--emit-k0-yaml", catalog, "--output"]
    inspect = [args.program, "--inspect-k0-yaml", catalog]
    opt_in = ["--narrow-split-workspace", "2"]
    fixture = HHS_CATALOG.replace("ArchitectureName: gfx950", "ArchitectureName: gfx90a").replace(
        "IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]").replace(
        "  GlobalSplitU: 0",
        """  GlobalSplitU: 2
  GlobalSplitUAlgorithm: MultipleBuffer
  _GlobalAccumulation: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  GlobalWriteVectorWidth: 1
  StreamK: 0
  LocalSplitU: 1
  ISA: [9, 0, 10]
  NumThreads: 256
  MIWaveTile: [1, 1]
  MIWaveGroup: [2, 2]""").replace("  GlobalSplitU: 1\n", "").replace(
        "  DepthU: 32", "  DepthU: 64").replace("  PrefetchGlobalRead: 1", "  PrefetchGlobalRead: 2")
    rejected = work / "narrow-catalog-rejected.s"
    for dtype, yaml in (("f16", fixture), ("bf16", fixture.replace("DataType: 4", "DataType: 7"))):
        catalog.write_text(yaml)
        source = work / f"{dtype}-split-catalog.s"
        subprocess.run([*emit, source, *opt_in], check=True, env=env)
        named = work / f"{dtype}-split-first.s"
        require_equal_bytes(named.read_bytes(), source.read_bytes(), f"{dtype} two-plane catalog assembly")
        row, = json.loads(subprocess.check_output([*inspect, *opt_in], env=env))["solutions"]
        if (row["status"], row["workspace_planes"], row["workspace_element_type"], row["requires_conversion"]) != (
                "accepted", 2, "f32", True):
            raise ValueError("two-plane catalog inspection did not identify the conversion contract")
        run = subprocess.run([*emit, rejected], capture_output=True, env=env)
        if run.returncode != 1 or rejected.exists() or b"require GlobalSplitU: 1" not in run.stderr:
            raise ValueError("ordinary catalog emission accepted an implicit two-plane launch")

    for old, new, diagnostic in (
        ("GlobalSplitU: 2", "GlobalSplitU: -1", b"GlobalSplitU: 2"),
        ("MacroTile0: 32", "GlobalSplitU: 1\n  MacroTile0: 32", b"GlobalSplitU: 2"),
        ("GlobalSplitUAlgorithm: MultipleBuffer", "GlobalSplitUAlgorithm: SingleBuffer", b"MultipleBuffer"),
        ("_GlobalAccumulation: MultipleBuffer", "_GlobalAccumulation: SingleBuffer", b"MultipleBuffer"),
        ("GlobalSplitUWorkGroupMappingRoundRobin: false", "GlobalSplitUWorkGroupMappingRoundRobin: true",
         b"non-coalesced"),
        ("GlobalSplitUCoalesced: false", "GlobalSplitUCoalesced: true", b"non-coalesced"),
        ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 2", b"non-coalesced"),
        ("StreamK: 0", "StreamK: 5", b"StreamK: 0"),
        ("DepthU: 64", "DepthU: 32", b"Narrow split workspace requires gfx90a"),
        ("MIWaveTile: [1, 1]", "MIWaveTile: [1, 2]", b"Unsupported K0 MIWaveTile"),
    ):
        catalog.write_text(fixture.replace(old, new, 1))
        run = subprocess.run([*emit, rejected, *opt_in], capture_output=True, env=env)
        if run.returncode != 1 or rejected.exists() or diagnostic not in run.stderr:
            raise ValueError(f"two-plane catalog accepted {new!r}: {run.stderr!r}")

    catalog.write_text(fixture)
    for options in (["--narrow-split-workspace", "3"], [*opt_in, *opt_in], [*opt_in, "--scheduler", "default"]):
        run = subprocess.run([*emit, rejected, *options], capture_output=True, env=env)
        if run.returncode != 2 or rejected.exists():
            raise ValueError(f"two-plane catalog accepted invalid options {options!r}")


GFX90A_MFMA_CATALOG = """\
ArchitectureName: gfx90a
LibraryType: Equality
ProblemType:
  OperationType: GEMM
  DataType: 4
  ComputeDataType: 0
  DestDataType: 0
  IndexAssignmentsA: [0, 3, 2]
  IndexAssignmentsB: [3, 1, 2]
  Batched: true
  StridedBatched: true
  HighPrecisionAccumulate: true
  UseBeta: true
  UseBias: 0
  Activation: false
  ActivationType: none
DefaultSolution:
  ISA: [9, 0, 10]
  WavefrontSize: 64
  MIWaveGroup: [2, 2]
  MatrixInstruction: [32, 32, 8, 1]
  WorkGroup: [64, 4, 1]
  NumThreads: 256
  PrefetchGlobalRead: 2
  GlobalSplitU: 1
  LocalSplitU: 1
  StreamK: 0
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  WorkGroupMappingXCC: 1
  WorkGroupMappingXCCGroup: -1
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  StaggerUMapping: 1
  AssertFree0ElementMultiple: 8
  AssertFree1ElementMultiple: 1
  AssertSummationElementMultiple: 1
Solutions:
- SolutionIndex: 16
  MacroTile0: 64
  MacroTile1: 128
  DepthU: 64
  MIWaveTile: [1, 2]
  WorkGroupMapping: 1
  SourceSwap: true
  StaggerU: 0
  StaggerUStride: 0
  GlobalWriteVectorWidth: 1
- SolutionIndex: 18
  MacroTile0: 128
  MacroTile1: 128
  DepthU: 32
  MIWaveTile: [2, 2]
  WorkGroupMapping: 8
  SourceSwap: true
  StaggerU: 4
  StaggerUStride: 128
  GlobalWriteVectorWidth: 2
- SolutionIndex: 5
  MacroTile0: 256
  MacroTile1: 128
  DepthU: 32
  MIWaveTile: [4, 2]
  WorkGroupMapping: 1
  SourceSwap: true
  StaggerU: 0
  StaggerUStride: 0
  GlobalWriteVectorWidth: 4
"""


def verify_gfx90a_mfma_catalog(args, work, env):
    catalog = work / "gfx90a-mfma32.yaml"
    select = [args.program, "--emit-k0-yaml", catalog]
    abi = ["--launch-abi", "standalone-v3-136"]
    for hhs in (False, True):
        fixture = GFX90A_MFMA_CATALOG
        if hhs:
            fixture = fixture.replace("DestDataType: 0", "DestDataType: 4")
        catalog.write_text(fixture)
        report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], env=env))
        expected = ((16, "64x128", ""), (18, "128x128", ""), (5, "256x128", "-scratch"))
        if report["summary"]["accepted"] != len(expected):
            raise ValueError("gfx90a MFMA 32x32x8 catalog did not admit the verified shapes")
        for row, (index, shape, profile) in zip(report["solutions"], expected, strict=True):
            config = f"k0-{shape}-mfma-32x32x8{profile}" + ("-hhs" if hhs else "")
            if (row["solution_index"], row["configuration"], row["launch_abi"], row["kernarg_bytes"],
                row["argument_fields"], row["ab_format"], row["cd_format"], row["requires_explicit_launch_abi"]) != (
                    index, config, abi[-1], 136, 26, "f16", "f16" if hhs else "f32", True):
                raise ValueError("gfx90a MFMA 32x32x8 catalog report lost its typed launch contract")
            output = work / f"{config}-catalog.s"
            subprocess.run([*select, "--output", output, "--solution-index", str(index), *abi], check=True, env=env)
            require_equal_bytes(output.read_bytes(), (work / f"{config}-first.s").read_bytes(), config)

    rejected = work / "gfx90a-mfma32-rejected.s"
    destination = ["--output", rejected, "--solution-index", "16"]
    base = [*select, *destination]
    for index in ("16", "5"):
        for target, packet, reason in (
            ([], [], b"requires --launch-abi standalone-v3-136"),
            ([], ["--launch-abi", "standalone-v3-192"], b"requires --launch-abi standalone-v3-136"),
            (["--target", "gfx942"], abi, b"output target matching ArchitectureName"),
        ):
            result = subprocess.run([*select, *target, "--output", rejected, "--solution-index", index, *packet],
                                    capture_output=True, env=env)
            if result.returncode == 0 or rejected.exists() or reason not in result.stderr:
                raise ValueError(f"gfx90a MFMA 32x32x8 accepted launch options {target + packet} {result.stderr!r}")
    for old, new, reason in (
        ("MacroTile0: 64", "MacroTile0: 192", b"requires a verified 64x128, 128x128 or 256x128 macro tile"),
        ("WorkGroupMapping: 1", "WorkGroupMapping: 6", b"stagger profile is unverified"),
        ("UseBias: 0", "UseBias: 1", b"standalone v3 alpha/beta packet"),
        ("UseBias: 0", "UseBias: 0\n  UseUniversalArgs: false", b"standalone v3 alpha/beta packet"),
        ("LibraryType: Equality", "LibraryType: GridBased", b"requires Equality"),
        ("GlobalSplitU: 1", "GlobalSplitU: 2", b"requires Equality"),
    ):
        catalog.write_text(GFX90A_MFMA_CATALOG.replace(old, new, 1))
        result = subprocess.run([*base, *abi], capture_output=True, env=env)
        if result.returncode == 0 or rejected.exists() or reason not in result.stderr:
            raise ValueError(f"gfx90a MFMA 32x32x8 accepted catalog mutation {new!r} {result.stderr!r}")


    catalog.write_text(GFX90A_MFMA_CATALOG.replace("GlobalWriteVectorWidth: 4", "GlobalWriteVectorWidth: 8"))
    result = subprocess.run([*select, "--output", rejected, "--solution-index", "5", *abi],
                            capture_output=True, env=env)
    if (result.returncode == 0 or rejected.exists()
            or b"stagger profile is unverified" not in result.stderr):
        raise ValueError("gfx90a scratch catalog accepted an unverified write vector width")


def add_gfx90a_replay_arguments(parser):
    for name in ("rocjitsu-runner", "rocjitsu-config", "ld-lld"):
        parser.add_argument("--" + name, type=lambda value: Path(value).absolute())


def validate_gfx90a_replay_arguments(parser, args):
    inputs = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if any(inputs) and (not all(inputs) or args.target != "gfx90a"):
        parser.error("gfx90a replay requires --target gfx90a, --rocjitsu-runner, --rocjitsu-config and --ld-lld")


def replay_gfx90a(args, obj, expected, *options):
    image = obj.with_suffix(".hsaco")
    subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
    dump = subprocess.check_output([args.llvm_readobj, "--notes", image], text=True)
    linked = metadata_contract(dump)
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (linked["version"] != expected["version"] or linked["args"] != expected["args"] or
            any(linked["kernel"][name] != expected["kernel"][name] for name in fields)):
        raise ValueError(f"{image} changed the gfx90a launch contract during linking")
    subprocess.run([args.rocjitsu_runner, args.rocjitsu_config, image, linked["kernel"]["name"], *options],
                   check=True, env=dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1"))


def alpha_beta_metadata(expected, *, hhs):
    omitted = {"AddressScaleAlphaVec", "bias", "biasType", "StrideBias",
               "activationType", "activationAlpha", "activationBeta"}
    fields = []
    for argument in expected["args"]:
        name = argument["name"]
        if name in omitted:
            continue
        field = {**argument}
        if hhs and name in ("C", "D"):
            field["value_type"] = "f16"
        if name.startswith("batchOffset"):
            field["offset"] = str(int(field["offset"]) - 36)
        fields.append(field)
    return {**expected, "args": fields,
            "kernel": {**expected["kernel"], "kernarg_segment_size": "136",
                       "max_flat_workgroup_size": "256"}}


def verify_gfx90a_mfma_32x32x8(args, work, expected, env):
    for hhs in (False, True):
        metadata = alpha_beta_metadata(expected, hhs=hhs)
        for shape, lds, profile in (("64x128", 59904, ""), ("128x128", 50688, ""),
                                    ("256x128", 59392, "-scratch")):
            config = f"k0-{shape}-mfma-32x32x8{profile}" + ("-hhs" if hhs else "")
            source, repeat = (work / f"{config}-{name}.s" for name in ("first", "repeat"))
            command = [args.program, "--emit-config", config, "--target", "gfx90a", "--output"]
            for output in (source, repeat):
                subprocess.run([*command, output], check=True, env=env)
            verify_cdna_pair(args, source, repeat, metadata, 136, lds,
                             matrix_opcode=rb"v_mfma_f32_32x32x8f16 ")
            if args.rocjitsu_runner and not profile:
                mode = "--gfx90a-mfma-32x32x8" + ("-hhs" if hhs else "")
                replay_gfx90a(args, source.with_suffix(".o"), metadata, mode, *shape.split("x"))
            rejected = work / f"{config}-bad-format.s"
            bad = subprocess.run([*command, rejected, "--cd-format", "bf16"], capture_output=True, env=env)
            if bad.returncode == 0 or rejected.exists():
                raise ValueError("gfx90a MFMA32x32x8 accepted a mismatched C/D packet")


    for unsupported in ("128x192", "256x128"):
        rejected = work / f"gfx90a-mfma-32x32x8-{unsupported}-rejected.s"
        bad = subprocess.run([args.program, "--emit-config", f"k0-{unsupported}-mfma-32x32x8",
                              "--target", "gfx90a", "--output", rejected], capture_output=True, env=env)
        if bad.returncode == 0 or rejected.exists():
            raise ValueError(f"gfx90a MFMA 32x32x8 accepted unverified tile {unsupported}")


def gfx942_fp8_metadata(expected, side, argument_bytes, threads, *, scaled):
    skipped = set() if scaled else {"AddressScaleAlphaVec", "bias", "biasType", "StrideBias",
                                    "activationType", "activationAlpha", "activationBeta"}
    scale_pointer = {"size": "8", "value_kind": "global_buffer",
                     "value_type": "f32", "address_space": "generic"}
    dtype = {side.upper(): "fp8", "C": "f16", "D": "f16"}
    fields = []
    for argument in expected["args"]:
        name = argument["name"]
        if name in skipped:
            continue
        field = {**argument, "value_type": dtype.get(name, argument["value_type"])}
        if scaled and int(field["offset"]) >= 104:
            field["offset"] = str(int(field["offset"]) + 16)
            if name == "AddressScaleAlphaVec":
                fields.extend(({**scale_pointer, "name": "AddressScaleA", "offset": "104"},
                               {**scale_pointer, "name": "AddressScaleB", "offset": "112"}))
        elif not scaled and name.startswith("batchOffset"):
            field["offset"] = str(int(field["offset"]) - 36)
        fields.append(field)
    return {**expected, "args": fields,
            "kernel": {**expected["kernel"], "kernarg_segment_size": str(argument_bytes),
                       "max_flat_workgroup_size": str(threads)}}


def verify_gfx942_fp8(args, work, expected, env, *, scaled):
    for side, tile, threads, lds_bytes in (("a", "32x16", 128, None),
                                            ("b", "32x16", 128, None),
                                            ("b", "64x16", 256, 54784)):
        argument_bytes = 192 if scaled else 136
        metadata = gfx942_fp8_metadata(expected, side, argument_bytes, threads, scaled=scaled)
        config = f"k0-{tile}-mfma16-fp8-{side}" + ("-scaled" if scaled else "")
        source, repeated = (work / f"{config}-{name}.s" for name in ("first", "repeat"))
        command = [args.program, "--emit-config", config, "--target"]
        for output in (source, repeated):
            subprocess.run([*command, "gfx942", "--output", output], check=True, env=env)
        assembly = verify_cdna_pair(args, source, repeated, metadata, argument_bytes, lds_bytes, target="gfx942")
        if not re.search(rb"\bv_cvt_f32_fp8", assembly):
            raise ValueError("gfx942 FNUZ input did not widen through LLVM's native converter")
        rejected = work / f"{config}-invalid-target.s"
        result = subprocess.run([*command, "gfx950", "--output", rejected], capture_output=True, env=env)
        if result.returncode == 0 or rejected.exists():
            raise ValueError("gfx950 accepted the gfx942 FNUZ encoding")


def verify_gfx942_fp8_catalog(args, work, env):
    catalog = work / "mixed-fp8.yaml"
    rejected = work / "mixed-fp8-rejected.s"
    select = [args.program, "--emit-k0-yaml", catalog, "--output"]
    fixture = """\
ArchitectureName: gfx942
ProblemType:
  OperationType: GEMM
  DataType: 4
  DataTypeA: {a}
  DataTypeB: {b}
  DestDataType: 4
  ComputeDataType: 0
  IndexAssignmentsA: [0, 3, 2]
  IndexAssignmentsB: [3, 1, 2]
  Batched: true
  StridedBatched: true
  UseBeta: true
  HighPrecisionAccumulate: true
{epilogue}
DefaultSolution:
  ISA: [9, 4, 2]
  GlobalSplitU: 1
  StreamK: 0
  WorkGroupMappingXCC: 1
  WorkGroupMappingXCCGroup: -1
  GlobalSplitUAlgorithm: MultipleBuffer
  GlobalSplitUCoalesced: false
  GlobalSplitUWorkGroupMappingRoundRobin: false
  ActivationFused: true
Solutions:
- SolutionIndex: 27
  LocalSplitU: 1
  GlobalWriteVectorWidth: 1
  WorkGroupMapping: 15
  PackedC0IndicesX: [0]
  PackedC1IndicesX: [1]
  MacroTile0: 32
  MacroTile1: 16
  DepthU: 64
  WavefrontSize: 64
  WorkGroup: [32, 4, 1]
  MatrixInstruction: [16, 16, 16, 1]
  MIWaveTile: [1, 1]
  MIWaveGroup: [2, 1]
  NumThreads: 128
  PrefetchGlobalRead: 2
"""
    unscaled = "  ActivationType: none"
    scaled = """\
  UseScaleAB: Scalar
  UseScaleAlphaVec: 1
  UseBias: 1
  BiasDataTypeList: [0, 4]
  Activation: true
  ActivationType: hipblaslt_all"""
    for side, a, b in (("a", 11, 4), ("b", 4, 11)):
        for epilogue, suffix, size, count in ((unscaled, "", 136, 26), (scaled, "-scaled", 192, 35)):
            yaml = fixture.format(a=a, b=b, epilogue=epilogue)
            catalog.write_text(yaml)
            abi = f"standalone-v3-{size}"
            label = f"k0-32x16-mfma16-fp8-{side}{suffix}"
            output, named = work / f"{label}-catalog.s", work / f"{label}-named.s"
            subprocess.run([*select, output, "--solution-index", "27", "--launch-abi", abi], check=True, env=env)
            subprocess.run([args.program, "--emit-config", label, "--target", "gfx942", "--output", named],
                           check=True, env=env)
            require_equal_bytes(named.read_bytes(), output.read_bytes(), label)
            report = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], env=env))
            row, = report["solutions"]
            formats = ("fp8-fnuz", "f16") if side == "a" else ("f16", "fp8-fnuz")
            if (row["status"], row["launch_abi"], row["kernarg_abi_version"], row["kernarg_bytes"],
                row["argument_fields"], row["a_format"], row["b_format"], row["requires_explicit_launch_abi"]) != (
                    "accepted", abi, 3, size, count, *formats, True):
                raise ValueError(f"wrong FP8 packet in the catalog report for {label}")
            wrong_abi = "standalone-v3-192" if size == 136 else "standalone-v3-136"
            for options in ([], ["--launch-abi", wrong_abi]):
                result = subprocess.run([*select, rejected, "--solution-index", "27", *options],
                                        capture_output=True, env=env)
                if result.returncode != 1 or rejected.exists() or abi.encode() not in result.stderr:
                    raise ValueError(f"FP8 catalog emission accepted an unconfirmed launch ABI for {label}")

    scaled_b = fixture.format(a=4, b=11, epilogue=scaled)
    for old, new, diagnostic in (
        ("DataTypeA: 4", "DataTypeA: 11", b"requires matching FP16 or BF16 A/B"),
        ("DestDataType: 4", "DestDataType: 0", b"requires strided A-free/B-K operands and FP16 C/D"),
        ("UseScaleAB: Scalar", "UseScaleAB: Vector", b"Scalar A/B scales"),
        ("UseBias: 1", "UseBias: 0", b"Scalar A/B scales"),
        ("UseBeta: true", "UseBeta: false", b"requires beta"),
        ("UseBeta: true", "UseBeta: true\n  UseUniversalArgs: true", b"requires the standalone v3 launch packet"),
        ("GlobalWriteVectorWidth: 1", "GlobalWriteVectorWidth: 1\n  _GlobalAccumulation: MultipleBufferSingleKernel",
         b"requires the scalar non-coalesced MultipleBuffer"),
        ("GlobalSplitU: 1", "GlobalSplitU: -1", b"require GlobalSplitU: 1"),
        ("StreamK: 0", "StreamK: 5", b"require StreamK: 0"),
        ("WorkGroupMapping: 15", "WorkGroupMapping: 1", b"requires WorkGroupMapping=15"),
        ("PackedC1IndicesX: [1]", "PackedC1IndicesX: [1, 2]", b"C axes [0] and [1]"),
        ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1", b"Mixed FP8 requires PrefetchGlobalRead: 2"),
    ):
        catalog.write_text(scaled_b.replace(old, new, 1))
        result = subprocess.run([*select, rejected, "--solution-index", "27", "--launch-abi", "standalone-v3-192"],
                                capture_output=True, env=env)
        if result.returncode != 1 or rejected.exists() or diagnostic not in result.stderr:
            raise ValueError(f"FP8 input did not reject {new!r} with {diagnostic!r}: {result.stderr!r}")


    wide = fixture.replace("MacroTile0: 32", "MacroTile0: 64").replace(
        "DepthU: 64", "DepthU: 128").replace("WorkGroup: [32, 4, 1]", "WorkGroup: [64, 4, 1]").replace(
        "MIWaveGroup: [2, 1]", "MIWaveGroup: [4, 1]").replace("NumThreads: 128", "NumThreads: 256")
    for epilogue, suffix, size, mapping, multiples, user_args in (
        (unscaled, "", 136, 1, (8, 8, 32), ""),
        (scaled, "-scaled", 192, 1, (1, 1, 1), "\n  SupportUserArgs: true"),
        (scaled, "-scaled", 192, 16, (8, 1, 1), ""),
    ):
        m, n, k = multiples
        yaml = wide.format(a=4, b=11, epilogue=epilogue + user_args).replace("  WorkGroupMapping: 15",
            f"  WorkGroupMapping: {mapping}\n  AssertFree0ElementMultiple: {m}"
            f"\n  AssertFree1ElementMultiple: {n}\n  AssertSummationElementMultiple: {k}")
        catalog.write_text(yaml)
        name = f"k0-64x16-mfma16-fp8-b{suffix}"
        abi = f"standalone-v3-{size}"
        output, named = work / f"fp8-wide-{size}-{mapping}-catalog.s", work / f"fp8-wide-{size}-{mapping}-named.s"
        subprocess.run([*select, output, "--solution-index", "27", "--launch-abi", abi], check=True, env=env)
        subprocess.run([args.program, "--emit-config", name, "--target", "gfx942", "--output", named],
                       check=True, env=env)
        require_equal_bytes(named.read_bytes(), output.read_bytes(), name)
        inspected, = json.loads(subprocess.check_output(
            [args.program, "--inspect-k0-yaml", catalog], env=env))["solutions"]
        if (inspected["status"], inspected["configuration"], inspected["launch_abi"]) != ("accepted", name, abi):
            raise ValueError("wrong 64x16 mixed FP8 row selected")

    for old, new, diagnostic in (
        ("DataTypeA: 4\n  DataTypeB: 11", "DataTypeA: 11\n  DataTypeB: 4", b"requires FNUZ on B"),
        ("WorkGroupMapping: 16", "WorkGroupMapping: 15", b"M/N/K element multiples"),
        ("AssertFree0ElementMultiple: 8", "AssertFree0ElementMultiple: 16", b"M/N/K element multiples"),
        ("DepthU: 128", "DepthU: 64", b"Unsupported K0 depth_u"),
    ):
        catalog.write_text(yaml.replace(old, new, 1))
        run = subprocess.run([*select, rejected, "--solution-index", "27", "--launch-abi", "standalone-v3-192"],
                             capture_output=True, env=env)
        if run.returncode != 1 or rejected.exists() or diagnostic not in run.stderr:
            raise ValueError(f"64x16 mixed FP8 did not reject {new!r} with {diagnostic!r}: {run.stderr!r}")


def run_cdna_checks(args, work):
    reference = assemble(args, args.reference, work / "original.o")
    expected = metadata_contract(reference)
    env = dict(os.environ, PATH="")
    if args.k1:
        command = [args.program, "--emit-config", "k1", "--target", args.target, "--output"]
        source, repeated = work / "k1.s", work / "repeat-k1.s"
        for output in (source, repeated):
            subprocess.run([*command, output], check=True, env=env)
        verify_cdna_pair(args, source, repeated, expected, 144, 6528, target=args.target)
        print(f"{args.target} K1: deterministic assembly and ELF with the original 144-byte ABI")
        return
    solution = work / "solution.yaml"
    outputs = set()
    for mode in range(3):
        solution.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
        command = [args.program, "--emit-k0-yaml", solution, "--target", "gfx90a", "--output"]
        source, repeated = (work / f"{name}-{mode}.s" for name in ("first", "repeat"))
        subprocess.run([*command, source], check=True, env=env)
        subprocess.run([*command, repeated], check=True, env=env)
        assembly = verify_cdna_pair(args, source, repeated, expected, 176, 12672)
        if mode == 2 and args.early_lds_publish:
            verify_early_publish(assembly.decode(), alternating=args.alternate_load_registers)
        outputs.add(assembly)
        print(f"gfx90a PGR {mode}: deterministic assembly and ELF, 176-byte ABI with 10 preloads")
    if len(outputs) != 3:
        raise ValueError("gfx90a did not use PrefetchGlobalRead")
    verify_gfx90a_mfma_32x32x8(args, work, expected, env)
    verify_gfx90a_mfma_catalog(args, work, env)
    verify_gfx90a_narrow_split(args, work, expected, env)
    verify_gfx90a_split_catalog(args, work, env)
    verify_gfx90a_catalog_target(args, work, env)
    verify_gfx942_catalog_target(args, work, env, expected)
    verify_gfx942_preshuffled_a(args, work, expected, env)
    verify_gfx942_fp8_catalog(args, work, env)
    verify_gfx942_fp8(args, work, expected, env, scaled=False)
    verify_gfx942_fp8(args, work, expected, env, scaled=True)
    verify_gfx942_deep_tiles(args, work, expected, env)
    verify_gfx942_hhs_depth128(args, work, expected, env)
    verify_gfx942_narrow_split(args, work, expected, env)
    verify_gfx942_compact_narrow_split(args, work, expected, env)
    verify_gfx942_four_workspace_planes(args, work, expected, env)

    for target in ("gfx90a", "gfx942"):
        for mode in range(3):
            solution.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
            command = [args.program, "--emit-k0-yaml", solution, "--target", target, "--output"]
            for copy in ("register32", "direct32"):
                first = work / f"{target}-{mode}-{copy}.s"
                repeat = work / f"{target}-{mode}-{copy}-repeat.s"
                if not args.k0_wide_staging or args.k0_wide_operand != "both":
                    result = subprocess.run([*command, first, "--lds-copy", copy], capture_output=True, env=env)
                    if result.returncode == 0 or first.exists() or b"require both-wide staging" not in result.stderr:
                        raise ValueError(f"{copy} accepted a {target} build without both-wide staging")
                    continue
                for output in (first, repeat):
                    subprocess.run([*command, output, "--lds-copy", copy], check=True, env=env)
                lds_bytes = 4096 * (mode + 1 if copy == "direct32" else 2)
                assembly = verify_cdna_pair(args, first, repeat, expected, 176, lds_bytes, target=target)
                is_direct = re.search(rb"(?m)^\s*(?:global_load_dword[^\n]* lds|global_load_lds_dword )", assembly)
                if bool(is_direct) != (copy == "direct32"):
                    raise ValueError(f"{target} PGR{mode} did not emit the selected {copy} transfer")

    configured = work / "configured.s"
    config = [args.program, "--emit-config"]
    target = ["--target", "gfx90a", "--output"]
    subprocess.run([*config, "k0", *target, configured], check=True, env=env)
    require_equal_bytes((work / "first-1.s").read_bytes(), configured.read_bytes(), "gfx90a default prefetch")
    output = work / "unexpected-control.s"
    run = subprocess.run([*config, "k0-16x16", *target, output], capture_output=True, env=env)
    if run.returncode != 1 or output.exists() or b"gfx90a supports LLVM K0 and K1" not in run.stderr:
        raise ValueError("gfx90a accepted the unsupported 16x16 control configuration")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument("--probe", type=lambda path: Path(path).resolve())
    parser.add_argument("--target", choices=("gfx950", "gfx90a", "gfx942"), default="gfx950")
    parser.add_argument("--k1", action="store_true")
    parser.set_defaults(lds_pilot=False)
    parser.add_argument("--k0-wide-staging", action="store_true")
    parser.add_argument("--early-lds-publish", action="store_true")
    parser.add_argument("--alternate-load-registers", action="store_true")
    parser.add_argument("--k0-wide-operand", choices=("both", "a", "b"), default="both")
    parser.add_argument("--backend-opt-level", type=int, choices=(1, 2), default=2)
    add_gfx90a_replay_arguments(parser)
    args = parser.parse_args()
    validate_gfx90a_replay_arguments(parser, args)
    if args.k1 and args.rocjitsu_runner:
        parser.error("use test_llvm_k1_yaml.py for grouped gfx90a replay")
    if args.k1 and args.target == "gfx950":
        parser.error("--k1 requires --target gfx90a or gfx942")
    if args.target == "gfx942" and not args.k1:
        parser.error("gfx942 K0 is checked with --target gfx90a")
    if args.target == "gfx950" and args.probe is None:
        parser.error("gfx950 schedule checks require --probe")
    with TemporaryDirectory(prefix="tl-k0-yaml-prefetch-") as work:
        check = run_checks if args.target == "gfx950" else run_cdna_checks
        check(args, Path(work))


if __name__ == "__main__":
    main()
