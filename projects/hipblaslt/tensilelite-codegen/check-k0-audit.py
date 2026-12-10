# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare an audit's selected, complete intervals from a fresh K0 emission."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("generator", "comparator", "span-map", "reference", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--interval", nargs=2, action="append", type=int, required=True,
                        metavar=("FIRST_LINE", "LAST_LINE"))
    options = parser.parse_args()

    mapping = json.loads(options.span_map.read_bytes())
    reference = options.reference.read_bytes()
    if len(reference) != mapping["bytes"] or sha(reference) != mapping["sha256"]:
        raise ValueError("Reference assembly does not match the saved map")
    spans = {(s["first_line"], s["last_line"]): s for s in mapping["spans"]}
    keys = [tuple(lines) for lines in options.interval]
    if len(set(keys)) != len(keys) or any(key not in spans for key in keys):
        raise ValueError("Audit intervals must identify distinct whole spans in the map")

    options.output.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="run-", dir=options.output.resolve()))
    print(f"Audit evidence: {work}", flush=True)
    subprocess.run([options.generator.resolve(), "--emit-k0", work / "kernel.s"], cwd=work, check=True)
    candidate = (work / "kernel.s").read_bytes()
    if len(candidate) != len(reference):
        raise ValueError("K0 size differs; see k0-exact-parity for the first difference")

    expected, actual = work / "expected", work / "actual"
    expected.mkdir()
    actual.mkdir()
    for key in keys:
        span = spans[key]
        start, end = span["start_byte"], span["end_byte"]
        prior, emitted = reference[start:end], candidate[start:end]
        if sha(prior) != span["sha256"]:
            raise ValueError(f"Reference interval {key} has the wrong digest")
        name = f"{key[0]:04d}-{key[1]:04d}.s"
        (expected / name).write_bytes(prior)
        (actual / name).write_bytes(emitted)
        print(f"{name}: {span['owner']} reference and candidate [{start}, {end}), SHA-256 {sha(emitted)}", flush=True)
    subprocess.run([options.comparator.resolve(), expected, actual], cwd=work, check=True)
    print(f"Matched {len(keys)} complete K0 audit spans")


if __name__ == "__main__":
    main()
