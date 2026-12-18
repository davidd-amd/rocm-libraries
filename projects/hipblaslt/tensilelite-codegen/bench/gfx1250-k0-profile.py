# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify gfx1250 K0 against CPU GEMM and count the GPU instructions rocJitsu executes."""

import argparse
import csv
import json
from pathlib import Path
import subprocess
import sys

from gfx90a import digest, GFX1250_K0_TILE, GFX1250_K0_WAVE_TILES
from rocjitsu_profile import profile_dispatch


CASES = {"aligned": 8, "k-tail": 8, "misaligned": 8, "n-edge": 10}
WAVE_FRAGMENT_CASES = {"aligned": (128, 64), "k-tail": (128, 64),
                       "large-aligned": (256, 256), "m-edge": (129, 64)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("manifest", "rocjitsu-runner", "rocjitsu-config", "output"):
        parser.add_argument(f"--{option}", type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--profile", action="append", help="profile name to analyze (default: all)")
    parser.add_argument("--case", action="append", choices=(*CASES, "large-aligned", "m-edge"), help="input to run (default: all)")
    args = parser.parse_args()
    try:
        manifest = json.loads(args.manifest.read_text())
        if manifest["target"] != "gfx1250":
            raise ValueError("Expected a gfx1250 K0 image manifest")
        profiles = manifest["profiles"]
        names = dict.fromkeys(args.profile or profiles)
        if not names or names.keys() - profiles.keys():
            raise ValueError("Expected existing profile names: " + ", ".join(profiles))
        geometry_schema = manifest.get("geometry_schema")
        if geometry_schema not in (None, 1):
            raise ValueError("Unsupported gfx1250 geometry schema")
        available_cases = WAVE_FRAGMENT_CASES if geometry_schema else CASES
        cases = dict.fromkeys(args.case or available_cases)
        if cases.keys() - available_cases.keys():
            raise ValueError("Case requires the corresponding gfx1250 profile manifest")
        rows = []
        for name in names:
            if Path(name).name != name or name in {".", ".."}:
                raise ValueError(f"Invalid profile name {name!r}")
            item = profiles[name]
            image = (args.manifest.parent / item["file"]).resolve()
            image_hash = digest(image)
            if image_hash != item["sha256"]:
                raise ValueError(f"Code-object hash mismatch for {name}")
            for case in cases:
                run = args.output / name / case
                fixture = ("--gfx1250-instruction-profile", case)
                if geometry_schema:
                    geometry = item.get("geometry")
                    if geometry not in (GFX1250_K0_TILE, *GFX1250_K0_WAVE_TILES.values()):
                        raise ValueError(f"{name} has unsupported gfx1250 geometry")
                    rows_per_tile, columns_per_tile = geometry["macro_tile"]
                    m, n = WAVE_FRAGMENT_CASES[case]
                    workgroups = ((m + rows_per_tile - 1) // rows_per_tile
                                  * ((n + columns_per_tile - 1) // columns_per_tile))
                    fixture = ("--gfx1250-wave-fragments-profile", case, f"{rows_per_tile}x{columns_per_tile}")
                else:
                    workgroups = CASES[case]
                mix, lds = profile_dispatch(args.rocjitsu_runner, args.rocjitsu_config, run,
                                            "gfx1250", image, manifest["symbol"], *fixture)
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
