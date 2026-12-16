# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Use StinkyTofu's checker queues to compare gfx90a K0 VMEM wait decisions."""

import argparse
from copy import deepcopy
import importlib.util
import json
from pathlib import Path
import sys


def load_checker(path):
    spec = importlib.util.spec_from_file_location("stinky_waitcnt_check", path)
    if spec is None or spec.loader is None:
        raise ValueError(f"Cannot load StinkyTofu's waitcnt-check from {path}")
    checker = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = checker
    spec.loader.exec_module(checker)
    return checker


def vmcnt(packed):
    # gfx9 packs the low four bits at [3:0] and high two at [15:14].
    return (packed & 15) | ((packed >> 10) & 48)


def instructions(block):
    ordinal = 0
    for record in block["body"]:
        if "packed_wait" in record:
            keep = vmcnt(record["packed_wait"])
            if keep < 63:
                yield None, keep
        elif record["op"] != "S_WAITCNT_lds_direct":
            yield ordinal, record
            ordinal += 1


def analyze(checker, blocks, *, insert):
    by_id = {block["id"]: block for block in blocks}
    wide = {block["id"] for block in blocks if block["name"].endswith((".wide", ".wide.odd"))}
    if not wide:
        raise ValueError("The captured K0 has no wide staging loop")
    # Keep every incoming CFG path and back edge that can reach the wide loop.
    scope = set(wide)
    while True:
        incoming = {b["id"] for b in blocks if scope.intersection(b["successors"])}
        if incoming <= scope:
            break
        scope.update(incoming)
    entry = blocks[0]["id"]
    if entry not in scope:
        raise ValueError("The wide loop is unreachable from K0's entry")
    preds = {bb: [] for bb in scope}
    for block in blocks:
        if block["id"] in scope:
            for succ in block["successors"]:
                if succ in scope:
                    preds[succ].append(block["id"])

    ck = checker.CK.LOAD
    events = {}
    for bb in scope:
        for ordinal, record in instructions(by_id[bb]):
            if ordinal is None:
                continue
            opcode = record["op"]
            if opcode.startswith("GLOBAL_LOAD_") and "LDS" not in opcode:
                dests = [checker.RegUnit("unit", unit) for unit in record["defs"]]
                if not dests:
                    raise ValueError(f"Global load {opcode} has no register destination")
                events[bb, ordinal] = checker.Instruction(opcode.lower(), dests=dests, uid=len(events) + 1)
            elif opcode.startswith(("GLOBAL_", "BUFFER_", "TBUFFER_", "FLAT_", "IMAGE_", "SCRATCH_",
                                    "DS_DIRECT", "S_SENDMSG")):
                raise ValueError(f"Unsupported VMEM or asynchronous instruction {opcode} on path to wide loop")

    def transfer(bb, exits, decisions=None):
        state = checker.CounterState()
        if bb == entry:
            state.queues[ck].append(checker.PerPredQueue())
        for pred in preds[bb]:
            if pred in exits:
                state.seed_from_pred(str(pred), exits[pred])

        preceding_wait = None
        for ordinal, record in instructions(by_id[bb]):
            if ordinal is None:
                state.trim_queue(ck, record)
                preceding_wait = record if preceding_wait is None else min(preceding_wait, record)
                continue
            # Match physical register units directly against all pending loads.
            # The checker normally resolves SSA reads. Here a physical def is
            # also a hazard when an older load can still write that register.
            touched = {checker.RegUnit("unit", unit) for unit in record["defs"] + record["uses"]}
            needed = min((checker.wait_to_drain(ck, state.count_from(ck, prod))
                          for prod in state.iter_ops(ck) if touched.intersection(prod.dests)), default=None)
            if needed is not None and insert:
                state.trim_queue(ck, needed)
            if decisions is not None and bb in wide and (needed is not None or preceding_wait is not None):
                decisions[bb, ordinal] = (needed, preceding_wait)
            preceding_wait = None
            if producer := events.get((bb, ordinal)):
                if any(len(queue.ops) >= 63 for queue in state.queues[ck]):
                    raise ValueError("VMEM queue saturation is outside the comparison")
                state.append_producer(producer, ck)
        return state

    exits = {}
    for _ in range(256):
        changed = False
        for block in blocks:
            bb = block["id"]
            if bb not in scope or (bb != entry and not any(pred in exits for pred in preds[bb])):
                continue
            state = transfer(bb, exits)
            if bb not in exits or not checker._states_equal(state, exits[bb]):
                exits[bb] = state
                changed = True
        if not changed:
            break
    else:
        raise ValueError("StinkyTofu queue analysis failed to converge")
    if not wide <= exits.keys():
        raise ValueError("The analysis did not visit all wide blocks")
    decisions = {}
    for bb in wide:
        transfer(bb, exits, decisions)
    return decisions


def make_plan(checker, before):
    decisions = analyze(checker, before, insert=True)
    waits = [[bb, ordinal, needed] for (bb, ordinal), (needed, _) in sorted(decisions.items())
             if needed is not None]
    if not waits:
        raise ValueError("The K0 wide loop has no modeled VMEM waits to insert")
    return {"before": before, "waits": waits}


def compare(checker, trace):
    def instructions_by_position(blocks):
        return {(block["id"], ordinal): (block["name"], record)
                for block in blocks for ordinal, record in instructions(block) if ordinal is not None}

    before = instructions_by_position(trace["before"])
    after = instructions_by_position(trace["after"])
    def cfg(blocks):
        return {block["id"]: block["successors"] for block in blocks}

    if before != after or cfg(trace["before"]) != cfg(trace["after"]):
        raise ValueError("LLVM changed non-wait instruction positions during wait insertion")
    proposed = analyze(checker, trace["before"], insert=True)
    stock = analyze(checker, trace["after"], insert=False)
    print("LLVM block", "instruction", "opcode", "LLVM vmcnt", "checker vmcnt",
          "pending hazard with LLVM waits", sep="\t")
    for point in sorted(proposed.keys() | stock.keys()):
        candidate, _ = proposed.get(point, (None, None))
        hazard, observed = stock.get(point, (None, None))
        name, record = before[point]
        print(f"bb.{point[0]}.{name}", point[1], record["op"], observed, candidate, hazard, sep="\t")
    return proposed, stock


def verify_checker(checker, trace):
    proposed, stock = compare(checker, trace)
    if any(hazard is not None for hazard, _ in stock.values()):
        raise ValueError("The VMEM checker found a register hazard in LLVM's wide loop")
    mutated = deepcopy(trace["after"])
    for block in mutated:
        if block["name"] not in ("lds.publish.wide", "lds.prefetch.wide"):
            continue
        for ordinal, record in instructions(block):
            point = (block["id"], ordinal)
            if ordinal is not None and record["op"].startswith("DS_WRITE_") and point in proposed:
                _, observed = stock.get(point, (None, None))
                if observed is not None and observed == proposed[point][0]:
                    # Remove the VMEM wait immediately before this LDS store.
                    index = next(i for i, mi in enumerate(block["body"]) if mi is record)
                    for mi in reversed(block["body"][:index]):
                        if "packed_wait" not in mi:
                            break
                        mi["packed_wait"] |= 0xC00F
                    hazard, _ = analyze(checker, mutated, insert=False).get(point, (None, None))
                    if hazard is not None:
                        print(f"Negative control: dropping the LLVM wait before {block['name']} "
                              f"{record['op']} exposed a dependency requiring vmcnt({hazard})")
                        return
                    raise ValueError("The queue checker missed the deliberately removed LDS wait")
    raise ValueError("No matching LDS wait available for the negative control")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checker", type=Path, required=True)
    parser.add_argument("--trace", type=Path, required=True)
    parser.add_argument("--plan", type=Path, help="write the wait plan computed from the pre-pass snapshot")
    args = parser.parse_args()
    checker = load_checker(args.checker)
    trace = json.loads(args.trace.read_text())
    if args.plan:
        args.plan.write_text(json.dumps(make_plan(checker, trace["before"])))
    else:
        compare(checker, trace)


if __name__ == "__main__":
    main()
