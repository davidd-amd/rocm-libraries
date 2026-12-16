# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the pass-through adapter and StinkyTofu-planned K0 waits against stock LLVM."""

import argparse
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from k0_wait_queue_audit import load_checker, make_plan, verify_checker
from test_k0_composition import metadata_contract
from test_llvm_k0_yaml_prefetch import K0_YAML, verify_gfx90a_pair
from test_llvm_ordinary_kernel import assemble


def verify_plan_controls_output(args, command, work, env, plan, source):
    # Tighten one wait so the generated assembly distinguishes insertion from pass-through.
    selected = next(row for row in plan["waits"] if row[2] > 0)
    old_keep = selected[2]
    selected[2] = 0
    plan_path = work / "tightened-plan.json"
    plan_path.write_text(json.dumps(plan))
    output = work / "tightened.s"
    subprocess.run([args.adapter, *command, output], check=True,
                   env=dict(env, TL_K0_WAIT_PLAN=str(plan_path)), stderr=subprocess.PIPE)
    paired = zip(source.read_text().splitlines(), output.read_text().splitlines(), strict=True)
    changes = [(old, new) for old, new in paired if old != new]
    if len(changes) != 1:
        raise ValueError("Tightening one planned wait should change exactly one assembly line")
    old, new = changes[0]
    if not old.lstrip().startswith("s_waitcnt") or f"vmcnt({old_keep})" not in old or (
            new != old.replace(f"vmcnt({old_keep})", "vmcnt(0)", 1)):
        raise ValueError(f"The wait plan did not control the expected machine instruction: {changes}")
    print(f"Tightening one planned wait changed only vmcnt({old_keep}) to vmcnt(0)")


def run_checks(args, work):
    reference = assemble(args, args.reference, work / "original.o")
    expected = metadata_contract(reference)
    witness = f'wait pass-through gfx90a {expected["kernel"]["name"]} changed=1'
    request = work / "solution.yaml"
    env = dict(os.environ, PATH="")
    env.pop("TL_K0_WAIT_AUDIT", None)
    env.pop("TL_K0_WAIT_PLAN", None)
    for mode in range(3):
        request.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
        command = ["--emit-k0-yaml", request, "--target", "gfx90a", "--output"]
        stock, adapted, repeated = (work / f"{name}-{mode}.s" for name in ("stock", "adapted", "repeat"))
        subprocess.run([args.stock, *command, stock], check=True, env=env)
        trace = work / "wait-trace.json"
        audit_env = dict(env, TL_K0_WAIT_AUDIT=str(trace)) if args.checker and mode == 2 else env
        result = subprocess.run([args.adapter, *command, adapted], check=True, env=audit_env,
                                stderr=subprocess.PIPE, text=True)
        if result.stderr.splitlines() != [witness]:
            raise ValueError(f"Expected one post-allocation wait adapter invocation for PGR {mode}, "
                             f"got {result.stderr!r}")
        if args.checker and mode == 2:
            checker = load_checker(args.checker)
            captured = json.loads(trace.read_text())
            plan = make_plan(checker, captured["before"])
            plan_path = work / "wait-plan.json"
            plan_path.write_text(json.dumps(plan))
            plan_env = dict(env, TL_K0_WAIT_PLAN=str(plan_path))
            witness_lines = [f'StinkyTofu planned waits inserted={len(plan["waits"])}', witness]
            verify_checker(checker, captured)
        else:
            plan_env = env
            witness_lines = [witness]
        result = subprocess.run([args.adapter, *command, repeated], check=True, env=plan_env,
                                stderr=subprocess.PIPE, text=True)
        if result.stderr.splitlines() != witness_lines:
            raise ValueError(f"Unexpected wait adapter result for PGR {mode}: {result.stderr!r}")
        verify_gfx90a_pair(args, stock, adapted, expected, 176, 12672)
        verify_gfx90a_pair(args, stock, repeated, expected, 176, 12672)
        print(f"K0 PGR {mode}: preserved full assembly, ELF, and the gfx90a launch ABI")
        if args.checker and mode == 2:
            print(f"StinkyTofu inserted {len(plan['waits'])} VMEM waits before LLVM ran")
            verify_plan_controls_output(args, command, work, env, plan, repeated)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stock", "adapter", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument("--checker", type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    with TemporaryDirectory(prefix="tensilelite-wait-adapter-") as work:
        run_checks(args, Path(work))


if __name__ == "__main__":
    main()
