# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Count instructions for the MI210 K0 tail and K1 grouped-routing controls."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import json
from pathlib import Path
import subprocess

from gfx90a import metadata_contract
from rocjitsu_profile import profile_dispatch


K0_CASES = ("full-blocks", "one-element-tail", "tail-odd-a-stride", "tail-odd-b-stride")
K1_CASES = ("standard", "skewed", "skewed-largest-first", "skewed-smallest-first")
K0_PROFILES = ("scalar-p1-lto-off", "wide-p1-lto-off", "wide-p1-lto-off-wide-k-tail",
               "wide-p2-lto-off-alternating-publish")
K1_PROFILES = ("o2-lto-off", "o2-lto-on", "o1-lto-off", "o1-lto-on")


def inputs(path, profiles, llvm):
    manifest = json.loads(path.read_text())
    if manifest["target"] != "gfx90a":
        raise ValueError(f"Expected a gfx90a manifest in {path}")
    for name in profiles:
        profile = manifest["profiles"][name]
        path_to_image = path.parent / profile["file"]
        digest = hashlib.sha256(path_to_image.read_bytes()).hexdigest()
        if digest != profile["sha256"]:
            raise ValueError(f"Code object hash mismatch for {name}")
        symbol = manifest.get("symbol")
        if symbol is None:
            notes = subprocess.check_output([llvm / "llvm-readobj", "--notes", path_to_image], text=True)
            symbol = metadata_contract(notes)["kernel"]["name"]
        yield name, path_to_image, symbol, digest


def count_run(args, task):
    kernel, image_info, route, case = task
    name, image, symbol, digest = image_info
    output = args.output / kernel / name / (route or "ordinary") / case
    if kernel == "k0":
        fixture = ("--gfx90a-k0-tail-profile", case)
        groups, threads = 4, 256
        receipt = "4096 CPU GEMM cells and preserved"
    else:
        fixture = ("--gfx90a-k1-route-profile", route, case)
        groups, records = (8, 3) if case == "standard" else (116, 9)
        threads = 64
        receipt = f"{route} K1, {records} records matched"
    mix, _ = profile_dispatch(args.runner, args.config, output, "gfx90a", image, symbol,
                              *fixture, lds_banks=False)
    replay = (output / "replay.log").read_text()
    if receipt not in replay or "padding" not in replay:
        raise ValueError(f"Missing GEMM and padding proof for {output}")
    if (mix["grid"], mix["workgroup"], mix["workgroups"], mix["waves_per_workgroup"]) != (
            [groups * threads, 1, 1], [threads, 1, 1], groups, threads // 64):
        raise ValueError(f"Unexpected dispatch geometry for {output}")
    executed = {mnemonic: item["executions"] for mnemonic, item in mix["mnemonics"].items()}
    return {"kernel": kernel, "profile": name, "route": route, "case": case, "sha256": digest,
            "workgroups": groups, "wave_instructions": mix["wave_instructions"],
            "mfma": mix["families"]["matrix"]["executions"],
            "lds": mix["families"]["lds"]["executions"],
            "vector_loads": sum(count for key, count in executed.items()
                                if key.startswith(("global_load", "buffer_load", "flat_load"))),
            "half_loads": executed.get("global_load_ushort", 0),
            "wide_loads": executed.get("global_load_dwordx2", 0),
            "scalar_loads": sum(count for key, count in executed.items() if key.startswith("s_load")),
            "control_instructions": mix["families"]["control"]["executions"],
            "waits": executed.get("s_waitcnt", 0), "barriers": executed.get("s_barrier", 0)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runner", "config", "k0-manifest", "k1-manifest", "llvm-bin", "output"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--k0-profile", action="append", help="profile from the K0 manifest to measure")
    parser.add_argument("--k1-profile", action="append", help="profile from the K1 manifest to measure")
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    k0_profiles = args.k0_profile or K0_PROFILES
    k1_profiles = args.k1_profile or K1_PROFILES
    tasks = [("k0", item, "", case) for item in inputs(args.k0_manifest, k0_profiles, args.llvm_bin)
             for case in K0_CASES]
    tasks += [("k1", item, route, case) for item in inputs(args.k1_manifest, k1_profiles, args.llvm_bin)
              for route in ("packed", "external") for case in K1_CASES]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(lambda task: count_run(args, task), tasks))
    with (args.output / "instruction-counts.tsv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0].keys(), delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"Verified {len(rows)} CPU GEMM dispatches and collected their instruction counts")


if __name__ == "__main__":
    main()
