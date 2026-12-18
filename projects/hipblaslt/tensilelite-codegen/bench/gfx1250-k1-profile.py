# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check both grouped gfx1250 K1 paths and compare executed instructions in rocJitsu."""

import argparse
import csv
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from gfx90a import digest
from rocjitsu_profile import profile_dispatch


CASES = {"aligned": 5, "holdout": 116, "late-records": 5}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("rocjitsu-runner", "rocjitsu-config", "output"):
        parser.add_argument(f"--{key}", type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--profile", nargs=2, metavar=("NAME", "RECEIPT"), action="append", required=True)
    parser.add_argument("--case", choices=CASES, action="append")
    parser.add_argument("--baseline", help="write a hardware timing manifest with this baseline profile")
    args = parser.parse_args()
    try:
        rows = []
        profiles = {}
        for name, receipt_path in args.profile:
            if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]*", name) or name in profiles:
                raise ValueError(f"Invalid or repeated profile name {name!r}")
            receipt_path = Path(receipt_path)
            receipt = json.loads(receipt_path.read_text())
            image = receipt_path.with_name("k1.hsaco").resolve()
            if (receipt["target"] != "gfx1250" or receipt["kernarg_bytes"] != 144
                    or digest(image) != receipt["code_object_sha256"]):
                raise ValueError(f"{name} does not match the linked gfx1250 K1 build receipt")
            profiles[name] = {
                "file": os.path.relpath(image, args.output),
                "sha256": receipt["code_object_sha256"],
                "staging": receipt["staging"],
                "prefetch": receipt["prefetch"],
            }
            if "generation" in receipt:
                profiles[name]["generation"] = receipt["generation"]
            for case in dict.fromkeys(args.case or CASES):
                for route in ("packed", "external"):
                    output = args.output / name / case / route
                    dispatch, lds = profile_dispatch(
                        args.rocjitsu_runner, args.rocjitsu_config, output, "gfx1250", image, receipt["symbol"],
                        "--k1-instruction-profile", route, case)
                    if (dispatch["workgroup"] != [32, 1, 1] or dispatch["grid"] != [32 * CASES[case], 1, 1]
                            or dispatch["waves_per_workgroup"] != 1 or dispatch["workgroups"] != CASES[case]):
                        raise ValueError(f"{name} used the wrong K1 workgroup grid")
                    counts = dispatch["mnemonics"]
                    rows.append({
                        "profile": name,
                        "staging": receipt["staging"],
                        "prefetch": receipt["prefetch"],
                        "code_object_sha256": receipt["code_object_sha256"],
                        "route": route,
                        "case": case,
                        "workgroups": CASES[case],
                        "wave_instructions": dispatch["wave_instructions"],
                        "wmma": dispatch["families"]["matrix"]["executions"],
                        "scalar_loads": sum(count["executions"] for op, count in counts.items()
                                            if op.startswith("s_load_")),
                        "vmem": dispatch["families"]["global"]["executions"],
                        "lds": lds["issues"],
                        "load_waits": counts.get("s_wait_loadcnt", {}).get("executions", 0),
                        "transposing_loads": counts.get("global_load_tr16_b128", {}).get("executions", 0),
                    })
        with (args.output / "profile.tsv").open("w", newline="") as out:
            table = csv.DictWriter(out, fieldnames=rows[0], delimiter="\t", lineterminator="\n")
            table.writeheader()
            table.writerows(rows)
        if args.baseline:
            if (len(profiles) < 2 or args.baseline not in profiles
                    or profiles.keys() & {"baseline-repeat", "hipblaslt"}):
                raise ValueError("Hardware timing needs two distinct profile names and a valid baseline")
            manifest = {"version": 1, "target": "gfx1250", "baseline": args.baseline, "profiles": profiles}
            (args.output / "hardware-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Wrote {len(rows)} rocJitsu profiles to {args.output / 'profile.tsv'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
