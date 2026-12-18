# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx1250 K0 against CPU GEMM and count the GPU instructions rocJitsu executes."""

import argparse
import csv
import json
from pathlib import Path
import subprocess
import sys

from gfx90a import digest
from rocjitsu_profile import profile_dispatch


CASES = {"aligned": 8, "k-tail": 8, "misaligned": 8, "n-edge": 10}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("manifest", "rocjitsu-runner", "rocjitsu-config", "output"):
        parser.add_argument(f"--{option}", type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--profile", action="append", help="profile name to analyze (default: all)")
    parser.add_argument("--case", action="append", choices=CASES, help="input to run (default: all)")
    args = parser.parse_args()
    try:
        manifest = json.loads(args.manifest.read_text())
        if manifest["target"] != "gfx1250":
            raise ValueError("Expected a gfx1250 K0 image manifest")
        profiles = manifest["profiles"]
        names = dict.fromkeys(args.profile or profiles)
        if not names or names.keys() - profiles.keys():
            raise ValueError("Expected existing profile names: " + ", ".join(profiles))
        rows = []
        for name in names:
            if Path(name).name != name or name in {".", ".."}:
                raise ValueError(f"Invalid profile name {name!r}")
            item = profiles[name]
            image = (args.manifest.parent / item["file"]).resolve()
            image_hash = digest(image)
            if image_hash != item["sha256"]:
                raise ValueError(f"Code-object hash mismatch for {name}")
            for case in dict.fromkeys(args.case or CASES):
                run = args.output / name / case
                mix, lds = profile_dispatch(args.rocjitsu_runner, args.rocjitsu_config, run,
                                            "gfx1250", image, manifest["symbol"],
                                            "--gfx1250-instruction-profile", case)
                workgroups = CASES[case]
                if (mix["workgroup"] != [128, 1, 1] or mix["grid"] != [128 * workgroups, 1, 1]
                        or mix["waves_per_workgroup"] != 4 or mix["workgroups"] != workgroups):
                    raise ValueError(f"{name} used the wrong K0 workgroup grid")
                counts = mix["mnemonics"]

                def executed(op):
                    return counts.get(op, {}).get("executions", 0)

                rows.append({
                    "profile": name, "case": case, "code_object_sha256": image_hash,
                    "workgroups": workgroups, "wave_instructions": mix["wave_instructions"],
                    "wmma": mix["families"]["matrix"]["executions"],
                    "vmem": mix["families"]["global"]["executions"], "lds": lds["issues"],
                    "barriers": executed("s_barrier_wait"), "load_waits": executed("s_wait_loadcnt"),
                    "transposing_loads": executed("global_load_tr16_b128"),
                })
        with (args.output / "profile.tsv").open("w", newline="") as output:
            table = csv.DictWriter(output, fieldnames=rows[0], delimiter="\t", lineterminator="\n")
            table.writeheader()
            table.writerows(rows)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Wrote {len(rows)} rocJitsu profiles to {args.output / 'profile.tsv'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
