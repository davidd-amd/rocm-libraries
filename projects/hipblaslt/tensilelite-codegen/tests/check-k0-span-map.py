# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
from copy import deepcopy
from hashlib import sha256
import json
from pathlib import Path


REFERENCE_BYTES = 410_345
REFERENCE_SHA256 = "183261189721b564bd4c6d655f4b7a818454968b056211125d8583d76da6a4ea"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate(span_map, reference, owner_checks):
    require(span_map["bytes"] == REFERENCE_BYTES and len(reference) == REFERENCE_BYTES,
            f"reference size: expected {REFERENCE_BYTES}, got {len(reference)}")
    require(span_map["sha256"] == REFERENCE_SHA256 and sha256(reference).hexdigest() == REFERENCE_SHA256,
            "reference SHA-256 mismatch")

    checks = span_map["owner_checks"]
    owners = {span["owner"] for span in span_map["spans"]}
    require(owners == set(checks), f"unmapped owner or check: {sorted(owners ^ set(checks))}")
    require(checks == owner_checks, "unknown owner or changed check name")

    previous_end = 0
    next_line = 1
    for index, span in enumerate(span_map["spans"]):
        start, end = span["start_byte"], span["end_byte"]
        label = f"span {index} ({span['owner']} — {span['region']})"
        require(type(start) is int and type(end) is int, f"{label}: byte offsets must be integers")
        require(start <= previous_end, f"{label}: gap [{previous_end}, {start})")
        require(start >= previous_end, f"{label}: overlap at {start}, previous end {previous_end}")
        require(start < end <= REFERENCE_BYTES, f"{label}: invalid interval [{start}, {end})")
        content = reference[start:end]
        require(sha256(content).hexdigest() == span["sha256"], f"{label}: SHA-256 mismatch")
        require(content.endswith(b"\n") and span["first_line"] == next_line,
                f"{label}: line start or terminating newline mismatch")
        next_line += content.count(b"\n")
        require(span["last_line"] == next_line - 1, f"{label}: unexpected last line")
        previous_end = end

    require(previous_end == REFERENCE_BYTES, f"trailing gap [{previous_end}, {REFERENCE_BYTES})")


def expect_failure(span_map, reference, owner_checks, expected):
    try:
        validate(span_map, reference, owner_checks)
    except ValueError as error:
        if expected not in str(error):
            raise ValueError(f"expected {expected!r}, got {error}") from error
    else:
        raise ValueError(f"mutation unexpectedly passed: {expected}")


def check_mutations(span_map, reference, owner_checks):
    for offset, expected in ((1, ": gap"), (-1, ": overlap")):
        changed_map = deepcopy(span_map)
        changed_map["spans"][1]["start_byte"] += offset
        expect_failure(changed_map, reference, owner_checks, expected)

    changed_reference = bytes([reference[0] ^ 1]) + reference[1:]
    expect_failure(span_map, changed_reference, owner_checks, "reference SHA-256 mismatch")
    wrong_owner = deepcopy(span_map)
    wrong_owner["spans"][0]["owner"] = "TL-UNKNOWN"
    wrong_owner["owner_checks"]["TL-UNKNOWN"] = "unknown-probe"
    expect_failure(wrong_owner, reference, owner_checks, "unknown owner or changed check name")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("span_map", type=Path)
    parser.add_argument("owner_checks", type=Path)
    args = parser.parse_args()
    try:
        span_map = json.loads(args.span_map.read_text())
        reference = (args.span_map.parent / span_map["reference"]).read_bytes()
        owner_checks = json.loads(args.owner_checks.read_text())
        validate(span_map, reference, owner_checks)
        check_mutations(span_map, reference, owner_checks)
    except (KeyError, OSError, TypeError, ValueError) as error:
        parser.exit(1, f"k0-span-map: {error}\n")
    print(f"Checked {len(span_map['spans'])} spans covering {len(reference)} bytes and four mutations.")


if __name__ == "__main__":
    main()
