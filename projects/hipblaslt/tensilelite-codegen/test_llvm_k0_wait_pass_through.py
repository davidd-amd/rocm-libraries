# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the pass-through adapter and StinkyTofu-style waits against stock LLVM."""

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


def verify_plan_controls_output(args, command, work, env, plan, source, counter):
    # Tighten one wait so the generated assembly distinguishes insertion from pass-through.
    old_keep = next(row[2] for row in plan if row[2] > 0)
    output = work / f"tightened-{counter}.s"
    subprocess.run([args.adapter, *command, output], check=True,
                   env=dict(env, TL_K0_STINKY_TIGHTEN=counter), stderr=subprocess.PIPE)
    paired = zip(source.read_text().splitlines(), output.read_text().splitlines(), strict=True)
    changes = [(old, new) for old, new in paired if old != new]
    if len(changes) != 1:
        raise ValueError("Tightening one planned wait should change exactly one assembly line")
    old, new = changes[0]
    field = "lgkmcnt" if counter == "lgkm" else "vmcnt"
    if not old.lstrip().startswith("s_waitcnt") or f"{field}({old_keep})" not in old or (
            new != old.replace(f"{field}({old_keep})", f"{field}(0)", 1)):
        raise ValueError(f"The wait plan did not control the expected machine instruction: {changes}")
    print(f"Tightening one planned wait changed only {field}({old_keep}) to {field}(0)")


def lgkm_sites(blocks):
    sites = {}
    for block in blocks:
        ordinal = 0
        keep = 15
        for instruction in block["body"]:
            if "packed_wait" in instruction:
                keep = min(keep, (instruction["packed_wait"] >> 8) & 15)
            elif instruction["op"] != "S_WAITCNT_lds_direct":
                if keep < 15:
                    sites[block["id"], ordinal] = (keep, instruction["op"])
                ordinal += 1
                keep = 15
    return sites


def machine_waits(blocks):
    waits = []
    for block in blocks:
        ordinal = 0
        for instruction in block["body"]:
            if instruction["op"] in ("S_WAITCNT_soft", "S_WAITCNT_lds_direct"):
                raise ValueError("Wait marker survived the machine wait pass")
            if "packed_wait" in instruction:
                waits.append((block["id"], ordinal, instruction["packed_wait"]))
            else:
                ordinal += 1
    return waits


def verify_waits(args, command, work, env, label, native_trace, witness, stock_assembly):
    # Capture stock LLVM at the same machine pass to account for inherited barrier waits.
    trace = work / f"stock-trace-{label}.json"
    stock_audit_assembly = work / f"stock-audit-{label}.s"
    result = subprocess.run([args.adapter, *command, stock_audit_assembly], check=True,
                            env=dict(env, TL_K0_WAIT_AUDIT=str(trace)), stderr=subprocess.PIPE, text=True)
    if result.stderr.splitlines() != [witness] or stock_audit_assembly.read_bytes() != stock_assembly.read_bytes():
        raise ValueError(f"The pass-through adapter differs from the stock executable for {label}")
    stock = json.loads(trace.read_text())
    if not stock["stock_wait_pass_ran"] or native_trace["stock_wait_pass_ran"]:
        raise ValueError("Expected only the stock reference to run LLVM's wait pass")
    expected_machine_waits = machine_waits(stock["after"])
    native_machine_waits = machine_waits(native_trace["after"])
    if native_machine_waits != expected_machine_waits:
        raise ValueError(f"Native machine waits differ from stock LLVM: "
                         f"{native_machine_waits} vs {expected_machine_waits}")
    native, markers = (native_trace[key] for key in ("inserted_lgkm", "lgkm_markers"))
    before, after = (lgkm_sites(stock[phase]) for phase in ("before", "after"))
    expected = [[bb, ordinal, keep] for (bb, ordinal), (keep, opcode) in sorted(after.items())
                if keep < before.get((bb, ordinal), (15, None))[0]]
    if sorted(native) != expected:
        raise ValueError(f"Native LGKM plan differs from the newly inserted LLVM waits: {native} vs {expected}")
    expected_markers = [[bb, ordinal, keep] for (bb, ordinal), (keep, _) in sorted(after.items())
                        if keep == before.get((bb, ordinal), (15, None))[0]]
    if sorted(markers) != expected_markers or (not args.k1 and len(expected_markers) != 2):
        raise ValueError(f"Native LGKM marker decisions differ from LLVM: {markers} vs {expected_markers}")
    print(f"{label}: matched all {len(expected_machine_waits)} packed machine waits, "
          f"including {len(expected)} LGKM data waits and {len(markers)} materialized LGKM markers")


def verify_case(args, work, env, command, label, expected, *, check_wide=False):
    stock, adapted, repeated = (work / f"{name}-{label}.s" for name in ("stock", "adapted", "repeat"))
    subprocess.run([args.stock, *command, stock], check=True, env=env)
    run_env = dict(env, TL_K0_NATIVE_WAIT_PASS="1") if args.native else env
    trace = work / "wait-trace.json"
    audit_env = dict(run_env, TL_K0_WAIT_AUDIT=str(trace)) if args.native else run_env
    result = subprocess.run([args.adapter, *command, adapted], env=audit_env,
                            stderr=subprocess.PIPE, text=True)
    if result.returncode != 0:
        raise ValueError(f"Wait adapter failed for {label}: {result.stderr}")
    witness = f'wait pass-through gfx90a {expected["kernel"]["name"]} changed=1'
    witness_lines = [witness]
    if args.native:
        captured = json.loads(trace.read_text())
        lgkm = captured["inserted_lgkm"]
        markers = captured["lgkm_markers"]
        emitted = captured["inserted"]
        verify_waits(args, command, work, env, label, captured, witness, stock)
        kernel = "K1" if args.k1 else "K0"
        witness_lines = [
            f"StinkyTofu planned waits inserted={len(emitted)}",
            f"{kernel} LGKM waits inserted={len(lgkm)} LGKM markers materialized={len(markers)}",
            f"{kernel} stock LLVM wait pass skipped",
        ]
    if result.stderr.splitlines() != witness_lines:
        raise ValueError(f"Unexpected wait adapter result for {label}: {result.stderr!r}")

    result = subprocess.run([args.adapter, *command, repeated], check=True, env=run_env,
                            stderr=subprocess.PIPE, text=True)
    if result.stderr.splitlines() != witness_lines:
        raise ValueError(f"Unexpected repeat wait adapter result for {label}: {result.stderr!r}")
    argument_bytes, lds_bytes = (144, 6528) if args.k1 else (176, 12672)
    verify_gfx90a_pair(args, stock, adapted, expected, argument_bytes, lds_bytes)
    verify_gfx90a_pair(args, adapted, repeated, expected, argument_bytes, lds_bytes)
    print(f"{label}: preserved full assembly, ELF, and the gfx90a launch ABI")

    if check_wide:
        checker = load_checker(args.checker)
        wide_blocks = {b["id"] for b in captured["before"] if b["name"].endswith((".wide", ".wide.odd"))}
        emitted_wide = sorted(site for site in emitted if site[0] in wide_blocks)
        plan = make_plan(checker, captured["before"])
        if emitted_wide != plan:
            raise ValueError(f"Native wide wait plan differs from the StinkyTofu checker: {emitted_wide} vs {plan}")
        verify_checker(checker, captured)
        print(f"The adapter matched the StinkyTofu checker at {len(plan)} wide-loop wait sites")
        verify_plan_controls_output(args, command, work, run_env, emitted, adapted, "vmem")
        verify_plan_controls_output(args, command, work, run_env, lgkm, adapted, "lgkm")


def verify_native_fixtures(args, work, env):
    command = [args.adapter, "--emit-config", "k1", "--target", "gfx90a", "--output"]
    native_env = dict(env, TL_K0_NATIVE_WAIT_PASS="1")
    for fixture in ("scalar-partial-wait", "vmem-store-depth"):
        result = subprocess.run([*command, work / f"{fixture}.s"], capture_output=True, text=True,
                                env=dict(native_env, TL_K0_NATIVE_WAIT_FIXTURE=fixture))
        if result.returncode != 0 or f"Checked native wait fixture: {fixture}" not in result.stderr.splitlines():
            raise ValueError(f"{fixture} failed: {result.stderr}")
    cases = {
        "BUNDLE": "Unsupported native wait bundle: BUNDLE",
        "S_MEMTIME": "Unsupported native wait instruction: S_MEMTIME",
        "S_DCACHE_INV": "Unsupported native wait instruction: S_DCACHE_INV",
        "S_SCRATCH_LOAD_DWORD_IMM": "Unsupported native wait instruction: S_SCRATCH_LOAD_DWORD_IMM",
        "BUFFER_LOAD_DWORD_OFFSET": "Unsupported native wait instruction: BUFFER_LOAD_DWORD_OFFSET",
        "S_SETREG_IMM32_B32": "Unsupported native wait instruction: S_SETREG_IMM32_B32",
        "partial-lgkm-soft-wait": "Unsupported native soft wait counters",
        "partial-vmem-soft-wait": "Unsupported native soft wait counters",
    }
    for fixture, diagnostic in cases.items():
        result = subprocess.run([*command, work / f"{fixture}.s"], capture_output=True, text=True,
                                env=dict(native_env, TL_K0_NATIVE_WAIT_FIXTURE=fixture))
        if result.returncode == 0 or f"LLVM ERROR: {diagnostic}" not in result.stderr.splitlines():
            raise ValueError(f"{fixture} did not fail with the expected diagnostic: {result.stderr}")
    print("Checked scalar partial waits, VMEM store depth, and unsupported native instructions")


def run_checks(args, work):
    reference = assemble(args, args.reference, work / "original.o")
    expected = metadata_contract(reference)
    env = dict(os.environ, PATH="")
    for name in ("TL_K0_WAIT_AUDIT", "TL_K0_STINKY_WAITS", "TL_K0_STINKY_LGKM", "TL_K0_STINKY_TIGHTEN",
                 "TL_K0_NATIVE_WAIT_PASS", "TL_K0_NATIVE_WAIT_FIXTURE"):
        env.pop(name, None)
    target = ["--target", "gfx90a", "--output"]
    if args.k1:
        verify_case(args, work, env, ["--emit-config", "k1", *target], "K1", expected)
        verify_native_fixtures(args, work, env)
        return

    request = work / "solution.yaml"
    for mode in range(3):
        request.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
        verify_case(args, work, env, ["--emit-k0-yaml", request, *target], f"K0-PGR{mode}", expected,
                    check_wide=bool(args.checker and mode == 2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stock", "adapter", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda path: Path(path).resolve())
    parser.add_argument("--native", action="store_true")
    parser.add_argument("--k1", action="store_true")
    parser.add_argument("--checker", type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    if args.checker and not args.native:
        parser.error("--checker requires --native")
    with TemporaryDirectory(prefix="tensilelite-wait-adapter-") as work:
        run_checks(args, Path(work))


if __name__ == "__main__":
    main()
