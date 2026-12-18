# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Run gfx950 K0 problems through rocJitsu and summarize the executed ISA."""

import argparse
import csv
import json
from pathlib import Path
import subprocess
import sys

from gfx90a import digest, K0_WIDE_TILES
from rocjitsu_profile import profile_dispatch


WORKLOADS = {
    "large-aligned": (256, 256, 224),
    "large-k-tail": (256, 256, 225),
    "aligned": (64, 128, 224),
    "k-tail": (64, 128, 225),
    "misaligned-k-tail": (64, 128, 225),
    "n-edge": (64, 129, 224),
}


def profile_image(args, manifest, name, image, geometry, case):
    run = args.output / case / name
    tile_rows, columns = geometry["macro_tile"]
    threads = geometry["threads"]
    dispatch, lds = profile_dispatch(args.rocjitsu_runner, args.rocjitsu_config, run, "gfx950",
                                     image, manifest["symbol"], "--gfx950-instruction-profile",
                                     str(threads), str(tile_rows), str(columns), case)
    m, n, k = WORKLOADS[case]
    groups = ((m + tile_rows - 1) // tile_rows) * ((n + columns - 1) // columns)
    if (dispatch["workgroup"] != [threads, 1, 1] or dispatch["workgroups"] != groups
            or dispatch["grid"] != [threads * groups, 1, 1] or dispatch["waves_per_workgroup"] != threads // 64
):
        raise ValueError(f"{name} reports disagree on the selected dispatch or LDS instructions")

    return {
        "profile": name,
        "case": case,
        "m": m,
        "n": n,
        "k": k,
        "code_object_sha256": digest(image),
        "workgroups": groups,
        "waves": groups * dispatch["waves_per_workgroup"],
        "wave_instructions": dispatch["wave_instructions"],
        "matrix_instructions": dispatch["families"]["matrix"]["executions"],
        "lds_instructions": lds["issues"],
        "lds_bank_model_cycles": lds["cycles"],
        "lds_bank_model_conflict_cycles": lds["extra_cycles"],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("manifest", "rocjitsu-runner", "rocjitsu-config", "output"):
        parser.add_argument(f"--{name}", type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--profile", action="append", help="profile name to analyze (repeatable, default: all)")
    parser.add_argument("--case", action="append", choices=WORKLOADS, help="case to run (repeatable, default: all)")
    args = parser.parse_args()
    try:
        manifest = json.loads(args.manifest.read_text())
        if manifest.get("target") != "gfx950" or manifest.get("geometry_schema") != 1:
            raise ValueError("Expected a gfx950 K0 manifest with geometry metadata")
        profiles = manifest["profiles"]
        requested = dict.fromkeys(args.profile or profiles)
        if not requested or requested.keys() - profiles.keys():
            raise ValueError("Expected existing profile names: " + ", ".join(profiles))
        rows = []
        args.output.mkdir(parents=True)
        for name in requested:
            if Path(name).name != name or name in {".", ".."}:
                raise ValueError(f"Invalid profile name {name!r}")
            item = profiles[name]
            image = args.manifest.parent / item["file"]
            geometry = item["geometry"]
            if geometry not in ({"macro_tile": [32, 32], "threads": 256}, *K0_WIDE_TILES):
                raise ValueError(f"Unsupported geometry for {name}")
            if digest(image) != item["sha256"]:
                raise ValueError(f"Code-object hash mismatch for {name}")
            for case in dict.fromkeys(args.case or WORKLOADS):
                rows.append(profile_image(args, manifest, name, image, geometry, case))
        with (args.output / "profile.tsv").open("w", newline="") as out:
            table = csv.DictWriter(out, fieldnames=rows[0], delimiter="\t", lineterminator="\n")
            table.writeheader()
            table.writerows(rows)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Wrote {len(rows)} rocJitsu profiles to {args.output / 'profile.tsv'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
