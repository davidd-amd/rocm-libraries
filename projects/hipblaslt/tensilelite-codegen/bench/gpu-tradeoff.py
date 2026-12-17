# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compute GPU and code-object generation trade-offs from verified paired receipts."""

import argparse
import importlib.util
import json
import math
from pathlib import Path
import statistics

from gfx90a import digest, distribution, read_samples

spec = importlib.util.spec_from_file_location("gpu_run", Path(__file__).with_name("gpu-run.py"))
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)


def delta(samples, candidate, baseline):
    return distribution([a - b for a, b in zip(samples[candidate], samples[baseline], strict=True)])


def clear_win(effect, repeat):
    return effect["p75"] < min(0, repeat["p25"])


def tradeoff(screen, confirm, baseline, repeat, candidate, baseline_ms, candidate_ms, enough_samples):
    first = delta(screen, candidate, baseline)
    second = delta(confirm, candidate, baseline)
    first_noise = delta(screen, repeat, baseline)
    second_noise = delta(confirm, repeat, baseline)
    result = {"screen_delta_us": first, "confirm_delta_us": second,
              "screen_aa_us": first_noise, "confirm_aa_us": second_noise,
              "gpu_us": statistics.median(confirm[candidate]),
              "baseline_gpu_us": statistics.median(confirm[baseline]),
              "code_object_ms": candidate_ms, "baseline_code_object_ms": baseline_ms}
    if not (clear_win(first, first_noise) and clear_win(second, second_noise)):
        lost = second["p25"] > max(0, second_noise["p75"])
        result["decision"] = "confirmed-runtime-loss" if lost and first["p25"] > max(
            0, first_noise["p75"]) else "inconclusive-runtime-effect"
    elif not enough_samples:
        result["decision"] = "runtime-win-generation-cost-provisional"
    elif candidate_ms <= baseline_ms:
        result["decision"] = "runtime-win-without-extra-generation-cost"
    else:
        result["decision"] = "runtime-win-with-extra-generation-cost"
        result["first_strictly_faster_use_count"] = math.floor(
            1000 * (candidate_ms - baseline_ms) / -second["median"]) + 1
    return result


def generation(profile):
    samples = [row["code_object"] for row in profile["generation"]["samples_ms"]]
    if not samples or any(not math.isfinite(value) or value <= 0 for value in samples):
        raise ValueError("Invalid code-object generation samples")
    return statistics.median(samples), len(samples)


def attach_generation(manifest, supplemental):
    if manifest["target"] != supplemental["target"]:
        raise ValueError("Generation and GPU targets differ")
    profiles = supplemental["profiles"]
    for name in manifest["profiles"]:
        if profiles[name]["sha256"] != manifest["profiles"][name]["sha256"]:
            raise ValueError(f"Generation and GPU image hashes differ for {name}")
    return profiles


def collect(kernel, stage_name, directory, manifest_path, manifest, cpu_reference):
    contract = run.read(run.CONTRACT)
    stage = contract["stages"][stage_name]
    target = manifest["target"]
    arms = tuple(manifest["profiles"])
    installed = not cpu_reference
    if kernel == "k1":
        routes = contract["k1"]["routes"]
        run.check_k1(directory, target, digest(manifest_path), arms, routes, stage, installed)
        receipt = run.read(directory / "verification.json")
        return {route: (value["device"], value["problems"], value["timings"]["samples_us"], "baseline-repeat")
                for route, value in receipt["routes"].items()}
    screen = contract["k0"]["screen"]
    all_cases = screen + contract["k0"]["holdout"]
    cases = screen if stage_name == "screen" else all_cases
    run.check_k0(directory, target, digest(manifest_path), arms, cases, all_cases, stage, installed)
    timing = run.read(directory / "results.json")
    repeat = timing.get("same_image_control", "scalar-repeat")
    profiles = (*arms, repeat, *(("hipblaslt",) if installed else ()))
    results = {}
    for case in cases:
        raw, proof = read_samples((directory / f"{case}.tsv").read_text(), stage["rounds"], profiles, target)
        samples = {name: [raw[index, name][0] for index in range(stage["rounds"])] for name in profiles}
        results[case] = (proof["device"], proof["problem"], samples, repeat)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kernel", choices=("k0", "k1"))
    for option in ("manifest", "screen", "confirm"):
        parser.add_argument("--" + option, required=True, type=Path)
    parser.add_argument("--generation-manifest", type=Path, help="new CPU samples for the same GPU image hashes")
    parser.add_argument("--cpu-reference", action="store_true")
    args = parser.parse_args()
    try:
        manifest = run.read(args.manifest)
        run.checked_images(args.manifest, manifest)
        phases = [collect(args.kernel, name, getattr(args, name), args.manifest, manifest, args.cpu_reference)
                  for name in ("screen", "confirm")]
        baseline = manifest.get("baseline", "scalar")
        profiles = (attach_generation(manifest, run.read(args.generation_manifest))
                    if args.generation_manifest else manifest["profiles"])
        baseline_ms, baseline_count = generation(profiles[baseline])
        minimum = run.read(run.CONTRACT)["generation_rounds"]["confirm"]
        for workload, (device, shape, screened, repeat) in phases[0].items():
            confirmed_device, confirmed_shape, confirmed, confirmed_repeat = phases[1][workload]
            if (device, shape, repeat) != (confirmed_device, confirmed_shape, confirmed_repeat):
                raise ValueError(f"Confirmation did not match the screen for {workload}")
            for candidate, profile in manifest["profiles"].items():
                if candidate == baseline:
                    continue
                candidate_ms, count = generation(profiles[candidate])
                result = tradeoff(screened, confirmed, baseline, repeat, candidate, baseline_ms,
                                  candidate_ms, min(baseline_count, count) >= minimum)
                print(json.dumps({"target": manifest["target"], "device": device["name"],
                                  "workload_or_route": workload, "candidate": candidate,
                                  "candidate_sha256": profile["sha256"], **result}))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"Trade-off report failed. {error}\n")


if __name__ == "__main__":
    main()
