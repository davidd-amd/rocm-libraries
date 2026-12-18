# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Run or validate a pinned K0/K1 GPU benchmark stage."""

import argparse
import json
from pathlib import Path
import subprocess
import sys

from gfx90a import digest, read_samples

BENCH = Path(__file__).resolve().parent
CONTRACT = BENCH / "gpu-run-v1.json"


def read(path):
    return json.loads(path.read_text())


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_device(result, target):
    require(result["device"]["target"].split(":", 1)[0] == target, "Device target mismatch")


def checked_images(manifest_path, manifest):
    for name, item in manifest["profiles"].items():
        require(digest(manifest_path.parent / item["file"]) == item["sha256"],
                f"Image checksum mismatch for {name}")


def check_k0(output, target, manifest_hash, arms, cases, all_cases, stage, installed):
    timing = read(output / "results.json")
    proof = read(output / "verification.json")
    require(timing["manifest_sha256"] == proof["manifest_sha256"] == manifest_hash,
            "K0 receipt has the wrong manifest digest")
    require(not timing["failures"] and not proof["failures"], "K0 reported a failed case")
    require(set(proof["verified"]) == set(all_cases), "K0 verification omitted a workload")
    require(set(timing["results"]) == set(cases), "K0 timing omitted or added a workload")
    require(all(timing[field] == stage[field] for field in ("warmups", "rounds")),
            "K0 timing sample settings changed")
    repeat = timing.get("same_image_control", "baseline-repeat")
    require(repeat in {"baseline-repeat", "scalar-repeat"} and repeat not in arms,
            "Invalid K0 same-image control")
    timings = (*arms, repeat, *(("hipblaslt",) if installed else ()))
    for case, row in proof["verified"].items():
        check_device(row, target)
        require(("hipblaslt" in row) == installed, "K0 comparator differs from the requested reference")
        if case in cases:
            result = timing["results"][case]
            require(result["device"] == row["device"] and result["problem"] == row["problem"],
                    "K0 timing lacks matching correctness")
            require(set(result["timings"]) == set(timings), "K0 timing is missing an image arm")
            samples, raw = read_samples((output / f"{case}.tsv").read_text(), stage["rounds"], timings, target)
            require(raw["device"] == row["device"] and raw["problem"] == row["problem"] and samples,
                    "K0 raw samples are missing or belong to another device or workload")
            require(raw.get("launches_per_sample", 0) >= 1, "K0 batch launch count missing")


def check_k1(output, target, manifest_hash, arms, routes, stage, installed):
    receipt = read(output / "verification.json")
    require(receipt["manifest_sha256"] == manifest_hash and receipt["target"] == target,
            "K1 receipt belongs to a different manifest or target")
    require(receipt["verification"] == "pass" and set(receipt["routes"]) == set(routes),
            "K1 lacks correctness proof for both routes")
    timings = {*arms, "baseline-repeat", *(("hipblaslt",) if installed else ())}
    for route in routes:
        result = receipt["routes"][route]
        require(result.get("fixture", "existing-three-records") == "existing-three-records",
                "K1 stage requires the three-record fixture")
        check_device(result, target)
        require(set(result["verified_profiles"]) == {*arms, "baseline-repeat"}, "K1 missing image proof")
        require(("hipblaslt" in result) == installed, "K1 comparator differs from the requested reference")
        timing = result["timings"]
        require(all(timing[field] == stage[field] for field in ("warmups", "rounds")),
                "K1 timing sample settings changed")
        require(timing.get("launches_per_sample", 1) == 1 and timing.get("sample_order", "rotating") == "rotating",
                "K1 shortlist timing requires single launches in rotating order")
        require(result.get("module_loading", {}).get("mode", "separate") == "separate",
                "K1 shortlist timing requires separately loaded modules")
        require(set(timing["samples_us"]) == timings
                and all(len(samples) == stage["rounds"] for samples in timing["samples_us"].values()),
                "K1 missing timing samples")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kernel", choices=("k0", "k1"))
    parser.add_argument("stage", choices=("screen", "confirm"))
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--device", default=0, type=int)
    parser.add_argument("--cpu-reference", action="store_true")
    parser.add_argument("--source-commit", help="generator source pin for a K0 run from a source archive")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check-only", action="store_true")
    mode.add_argument("--mock-receipt", action="store_true", help="check fixtures and mark the result as mock")
    args = parser.parse_args()

    try:
        contract = read(CONTRACT)
        manifest = read(args.manifest)
        checked_images(args.manifest, manifest)
        target = manifest["target"]
        manifest_hash = digest(args.manifest)
        stage = contract["stages"][args.stage]
        screen = contract["k0"]["screen"]
        all_cases = screen + contract["k0"]["holdout"]
        cases = screen if args.stage == "screen" else all_cases
        installed = not args.cpu_reference
        if not args.check_only and not args.mock_receipt:
            if args.kernel == "k0":
                command = [BENCH / "gfx90a.py", "run", "--batch-timing"]
                command += [option for case in cases for option in ("--case", case)]
                if installed:
                    command.append("--time-hipblaslt")
                if args.source_commit:
                    command += ["--source-commit", args.source_commit]
            else:
                command = [BENCH / "gfx90a-k1.py", "--target", target]
            if args.cpu_reference:
                command.append("--cpu-only")
            subprocess.run([sys.executable, *command, "--manifest", args.manifest, "--output", args.output,
                            "--device", str(args.device), "--warmups", str(stage["warmups"]),
                            "--rounds", str(stage["rounds"])], check=True)
        arms = tuple(manifest["profiles"])
        if args.kernel == "k0":
            check_k0(args.output, target, manifest_hash, arms, cases, all_cases, stage, installed)
        else:
            check_k1(args.output, target, manifest_hash, arms, contract["k1"]["routes"], stage, installed)
    except (OSError, KeyError, TypeError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"GPU stage failed. {error}\n")
    print(json.dumps({"contract_sha256": digest(CONTRACT), "manifest_sha256": manifest_hash,
                      "kernel": args.kernel, "stage": args.stage, "target": target,
                      "mock": args.mock_receipt, "receipt": "accepted"}))


if __name__ == "__main__":
    main()
