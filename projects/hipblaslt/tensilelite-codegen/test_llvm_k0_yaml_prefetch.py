# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify how the K0 YAML prefetch field changes the emitted gfx950 schedule."""

import argparse
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_llvm_ordinary_kernel import (
    assemble, scalar_staging_assembly, verify_abi, verify_lds_sequence, verify_wide_staging,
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


def verify_prefetch(mode, assembly, *, carried_copies=False):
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
        first_read = ahead[0] if carried_copies else primed[0]
        if any("vmcnt(" in op for op in instructions[first_read:mfmas[-1]]):
            raise ValueError("prefetch 2: an early global wait drains the queue before MFMA")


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
        if args.k0_wide_staging:
            verify_prefetch(mode, scalar_staging_assembly(instructions), carried_copies=True)
            verify_wide_staging(instructions, mode)
        else:
            verify_prefetch(mode, instructions)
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("probe", "program", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda path: Path(path).resolve())
    parser.set_defaults(lds_pilot=False)
    parser.add_argument("--k0-wide-staging", action="store_true")
    with TemporaryDirectory(prefix="tl-k0-yaml-prefetch-") as work:
        run_checks(parser.parse_args(), Path(work))


if __name__ == "__main__":
    main()
