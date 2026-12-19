# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx950 prefetch schedules and the retargeted CDNA launch contracts."""

import argparse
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
  Batched: true
  StridedBatched: true
  GroupedGemm: false
DefaultSolution:
  DepthU: -1
  PrefetchGlobalRead: 2
  WavefrontSize: 64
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
    catalog.write_text(K0_CATALOG)
    for index, config in ((54, "64x64"), (55, "64x32"), (62, "32x64")):
        selected = work / f"catalog-{index}.s"
        named = work / f"named-{index}.s"
        subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", selected,
                        "--solution-index", str(index)], check=True)
        subprocess.run([args.program, "--emit-config", f"k0-{config}-256-mfma32", "--output", named], check=True)
        require_equal_bytes(named.read_bytes(), selected.read_bytes(), f"catalog index {index}")
        assemble(args, selected, selected.with_suffix(".o"))

    catalog.write_text(K0_YAML.replace("SolutionIndex: 0", "SolutionIndex: 200"))
    alias = work / "catalog-200.s"
    subprocess.run([args.program, "--emit-k0-yaml", catalog, "--target", "gfx950", "--output", alias,
                    "--solution-index", "200", "--scheduler", "default"], check=True)
    require_equal_bytes(baseline.read_bytes(), alias.read_bytes(), "ordinary geometry at catalog index 200")

    rejected = work / "invalid-catalog.s"
    command = [args.program, "--emit-k0-yaml", catalog, "--output", rejected, "--solution-index"]
    for yaml, index, diagnostic in (
        (K0_CATALOG, "1337", b"exactly one solution with index 1337"),
        (K0_CATALOG.replace("SolutionIndex: 55", "SolutionIndex: 54"), "54", b"exactly one solution with index 54"),
        (K0_CATALOG, "0", b"Unsupported K0 YAML macro tile"),
        (K0_CATALOG.replace("DepthU: 32", "DepthU: 64"), "54", b"Unsupported K0 depth_u"),
        (K0_CATALOG.replace("MIWaveTile: [2, 2]", "MIWaveTile: [1, 4]"), "54", b"Unsupported K0 MIWaveTile"),
        (K0_CATALOG.replace("GroupedGemm: false", "GroupedGemm: true"), "54", b"GroupedGemm disabled"),
        (K0_CATALOG.replace("DataType: 4", "DataType: 7"), "54", b"requires FP16 A/B"),
        (K0_CATALOG.replace("[3, 0, 2]", "[0, 3, 2]"), "54", b"Unsupported K0 ProblemType.IndexAssignments"),
        (K0_CATALOG.replace("GroupedGemm: false", "GroupedGemm: false\n  UseE: true"), "54",
         b"Unsupported K0 ProblemType.UseE"),
        (K0_CATALOG, "-1", b"Expected an unsigned integer for --solution-index"),
    ):
        catalog.write_text(yaml)
        result = subprocess.run([*command, index], capture_output=True)
        if result.returncode == 0 or result.stdout or rejected.exists() or diagnostic not in result.stderr:
            raise ValueError(f"invalid catalog selection {index} was not rejected with {diagnostic!r}")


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

    for old, new, diagnostic in (
        ("PrefetchGlobalRead: 1", "PrefetchGlobalRead: 3", b"Unsupported K0 PrefetchGlobalRead"),
        ("  PrefetchGlobalRead: 1\n", "", b"PrefetchGlobalRead"),
        ("DepthU: 32", "DepthU: 64", b"Unsupported K0 depth_u"),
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


def verify_cdna_pair(args, source, repeated, expected, argument_bytes, lds_bytes, *, target="gfx90a"):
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
    verify_object(inspection, symbol, target=target)
    descriptor = kernel_descriptor(inspection)
    for name, value in descriptor_fields.items():
        if descriptor[name] != value:
            raise ValueError(f"{target} descriptor {name} is {descriptor[name]}, expected {value}")
    if not re.search(rb"v_mfma_f32_16x16x16_?f16 ", assembly):
        raise ValueError(f"No {target} FP16 matrix instruction")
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
    args = parser.parse_args()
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
