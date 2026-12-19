# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Audit generator admission against a fixed, hashed sample of Tensile catalogs."""

import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import subprocess

LOGIC_DIRECTORY = Path(
    "projects/hipblaslt/library/src/amd_detail/rocblaslt/src/Tensile/Logic/asm_full"
)


def inspect_catalog(program, mode, logic, entry):
    relative = Path(entry["source_from_asm_full"])
    path = (logic / relative).resolve()
    if not path.is_relative_to(logic):
        raise ValueError(f"catalog path escapes the logic directory: {relative}")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if digest != entry["sha256"]:
        raise ValueError(f"{relative} has SHA-256 {digest}, expected {entry['sha256']}")

    expected_rows = int(entry["catalog_rows"])
    file_info = {
        "source": relative.as_posix(), "sha256": digest,
        "target": entry["target"], "rows": expected_rows,
    }
    result = subprocess.run([program, f"--inspect-{mode}-yaml", path],
                            capture_output=True, text=True, timeout=180)
    if result.returncode == 1:
        reason = next(iter(result.stderr.splitlines()), "catalog could not be parsed")
        return {**file_info, "accepted": 0, "rejected": 0, "unparsed": expected_rows}, [], {
            ("document", reason): expected_rows
        }
    result.check_returncode()
    report = json.loads(result.stdout)
    rows = report["solutions"]
    if report["version"] != 1 or report["architecture"] != entry["target"] or len(rows) != expected_rows:
        raise ValueError(f"{relative} changed its report version, architecture, or row count")
    accepted = [row for row in rows if row["status"] == "accepted"]
    rejected = Counter((row["stage"], row["reason"]) for row in rows if row["status"] == "rejected")
    if (report["summary"]["accepted"] != len(accepted) or report["summary"]["rejected"] != rejected.total() or
            len(accepted) + rejected.total() != expected_rows):
        raise ValueError(f"{relative} has inconsistent row and summary counts")
    return {**file_info, "accepted": len(accepted), "rejected": rejected.total(), "unparsed": 0}, accepted, rejected


def audit(program, mode, source_root, sample):
    logic = (source_root / LOGIC_DIRECTORY).resolve()
    files, solutions = [], []
    blocked = Counter()
    by_target = {}
    with sample.open(newline="") as stream:
        entries = csv.DictReader(stream, delimiter="\t")
        sources = set()
        for entry in entries:
            source = entry["source_from_asm_full"]
            if source in sources:
                raise ValueError(f"duplicate catalog in sample: {source}")
            file_info, accepted, reasons = inspect_catalog(program, mode, logic, entry)
            sources.add(source)
            files.append(file_info)
            solutions.extend({"source": source, "target": entry["target"], **row} for row in accepted)
            target = by_target.setdefault(entry["target"], Counter())
            target.update({key: file_info[key] for key in ("rows", "accepted", "rejected", "unparsed")})
            blocked.update({(entry["target"], stage, reason): count
                            for (stage, reason), count in reasons.items()})
    if not files:
        raise ValueError("the sample contains no catalog files")
    ranked = sorted(blocked.items(), key=lambda item: (-item[1], item[0]))
    return {
        "mode": mode,
        "files": files,
        "by_target": by_target,
        "accepted_solutions": solutions,
        "blockers": [{"target": target, "stage": stage, "reason": reason, "rows": count}
                     for (target, stage, reason), count in ranked],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "source-root", "sample"):
        parser.add_argument("--" + name, required=True, type=lambda value: Path(value).resolve())
    parser.add_argument("--mode", choices=("k0", "k1"), required=True)
    args = parser.parse_args()
    report = audit(args.program, args.mode, args.source_root, args.sample)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
