# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Analyze matched K0 device timings after the correctness gate."""

import argparse
import csv
from itertools import combinations, product
import json
import math
from pathlib import Path
import statistics
import sys

from gfx90a import (DEFAULT_STAGING, SCHEDULERS, TARGET, TARGETS, digest, distribution, parse_samples,
                    read_production, read_samples, read_verified)

LEVELS = {
    "staging": ("scalar", "wide-a", "wide-b", "wide"),
    "prefetch": (0, 1, 2),
    "lto": ("off", "on"),
    "backend_opt": (2, 1),
    "scheduler": SCHEDULERS,
    "lds_publish": ("default", "early", "alternating"),
    "k_tail": ("default", "wide-blocks"),
    "lds_layout": ("padded", "compact"),
}
FIELDS = ("case", "contrast", "contexts", "rounds", "median_pct", "p25_pct",
          "p75_pct", "aa_band_pct", "signal")


def configurations(manifest):
    profiles = manifest["profiles"]
    legacy = "baseline" not in manifest
    if (manifest["target"] not in TARGETS or not profiles
            or (legacy and (manifest["target"] != TARGET or manifest["prefetch"] != 2 or set(profiles) != set(DEFAULT_STAGING)))):
        raise ValueError("Expected a K0 build manifest")
    settings = {}
    for name, profile in profiles.items():
        values = ((name, manifest["prefetch"], "on", 2, "default", "default", "default", "padded") if legacy else
                  (profile["staging"], profile["prefetch"], profile["lto"], profile.get("backend_opt", 2),
                   profile.get("scheduler", "default"), profile.get("lds_publish", "default"),
                   profile.get("k_tail", "default"), profile.get("lds_layout", "padded")))
        for (axis, allowed), value in zip(LEVELS.items(), values, strict=True):
            if type(value) is not type(allowed[0]) or value not in allowed:
                raise ValueError(f"{name} has an invalid {axis} value {value!r}")
        if values in settings:
            raise ValueError(f"Duplicate experiment settings for {settings[values]} and {name}")
        settings[values] = name
    return settings


def contrasts(settings, by_context):
    axes = tuple(LEVELS)
    # Each context contains the same settings on every axis outside the contrast.
    for order in (1, 2):
        for indices in combinations(range(len(axes)), order):
            levels = [tuple(level for level in LEVELS[axes[index]]
                            if any(key[index] == level for key in settings)) for index in indices]
            for pairs in product(*(combinations(values, 2) for values in levels)):
                label = " x ".join(f"{axes[index]} {low}->{high}" for index, (low, high)
                                   in zip(indices, pairs, strict=True))
                contexts = []
                for key in settings:
                    if any(key[index] != low for index, (low, _) in zip(indices, pairs, strict=True)):
                        continue
                    cells = []
                    for arm in product(*pairs):
                        cell = list(key)
                        for index, value in zip(indices, arm, strict=True):
                            cell[index] = value
                        cells.append(tuple(cell))
                    if all(cell in settings for cell in cells):
                        context = tuple(settings[cell] for cell in cells)
                        if by_context:
                            fixed = ", ".join(f"{axis}={key[index]}" for index, axis in enumerate(axes)
                                              if index not in indices)
                            yield f"{label} [{fixed}]", [context]
                        else:
                            contexts.append(context)
                if contexts:
                    yield label, contexts
    # The four staging profiles also form a two-by-two experiment over widening A and B independently.
    label = "wide A x wide B"
    contexts = []
    for staging, *fixed in settings:
        if staging != "scalar":
            continue
        cells = [(mode, *fixed) for mode in ("scalar", "wide-b", "wide-a", "wide")]
        if all(cell in settings for cell in cells):
            context = tuple(settings[cell] for cell in cells)
            if by_context:
                held = ", ".join(f"{axis}={value}" for axis, value in zip(axes[1:], fixed, strict=True))
                yield f"{label} [{held}]", [context]
            else:
                contexts.append(context)
    if contexts:
        yield label, contexts


def load_report(path, manifest_sha):
    report = json.loads(path.read_text())
    if report["manifest_sha256"] != manifest_sha or report["failures"]:
        raise ValueError(f"{path.name} must record a successful run for the supplied manifest")
    return report


def read_case(directory, case, verified, timed, rounds, profiles, baseline, generated_count, time_production, target,
              *, cpu_only=False):
    if Path(case).name != case or case in ("", ".", ".."):
        raise ValueError(f"Invalid workload name {case!r}")
    check_text = (directory / f"{case}.check.tsv").read_text()
    check_rows, check_identity = read_verified(check_text, generated_count, target)
    if any(row[0] == "sample" for row in check_rows):
        raise ValueError(f"{case} has no matching untimed correctness receipt")
    if cpu_only:
        if "hipblaslt" in verified or any(row[0] == "hipblaslt" for row in check_rows):
            raise ValueError(f"{case} CPU-only verification includes a hipBLASLt result")
    else:
        production = verified["hipblaslt"]
        if not all(production[field] for field in ("revision", "solution_name", "kernel_name")):
            raise ValueError(f"{case} has no installed hipBLASLt solution receipt")
        if read_production(check_rows) != production:
            raise ValueError(f"{case} has no matching untimed correctness receipt")
    text = (directory / f"{case}.tsv").read_text()
    samples, identity = read_samples(text, rounds, profiles, target)
    if identity.pop("launches_per_sample", None) != timed.get("launches_per_sample"):
        raise ValueError(f"Launch count differs across the {case} timing records")
    if (identity != check_identity
            or any(timed[field] != identity[field] or verified[field] != identity[field] for field in identity)):
        raise ValueError(f"Workload or device identity differs across the {case} records")
    if timed["timings"] != parse_samples(text, rounds, profiles, baseline, target)["timings"]:
        raise ValueError(f"{case} raw samples do not match results.json")
    if time_production:
        raw_production = read_production([line.split("\t") for line in text.splitlines()])
        if timed.get("hipblaslt") != production or raw_production != production:
            raise ValueError(f"The installed hipBLASLt timing and verification used different solutions for {case}")
    return {key: math.log(device) if device > 0 else None for key, (device, _) in samples.items()}


def percent(log_ratio):
    return 100 * math.expm1(log_ratio)


def describe(case, label, contexts, logarithms, rounds, noise):
    interaction = len(contexts[0]) == 4
    row = {"case": case, "contrast": label, "contexts": len(contexts), "rounds": rounds,
           "median_pct": None, "p25_pct": None, "p75_pct": None,
           "aa_band_pct": percent(noise * (2 if interaction else 1)) if noise is not None else None,
           "signal": "timer resolution"}
    effects = []
    for round_index in range(rounds):
        context_effects = []
        for context in contexts:
            values = [logarithms[round_index, name] for name in context]
            if None in values:
                return row
            if interaction:
                low_low, low_high, high_low, high_high = values
                context_effects.append((high_high - low_high) - (high_low - low_low))
            else:
                low, high = values
                context_effects.append(high - low)
        effects.append(statistics.mean(context_effects))
    observed = distribution(effects)
    row.update({f"{key}_pct": percent(value) for key, value in observed.items()})
    threshold = noise * (2 if interaction else 1) if noise is not None else None
    if threshold is None:
        row["signal"] = "A/A unresolved"
    elif observed["p75"] < -threshold:
        row["signal"] = "negative beyond A/A"
    elif observed["p25"] > threshold:
        row["signal"] = "positive beyond A/A"
    else:
        row["signal"] = "overlaps A/A"
    return row


def analyze(args):
    manifest = json.loads(args.manifest.read_text())
    settings = configurations(manifest)
    sha = digest(args.manifest)
    proof = load_report(args.run_dir / "verification.json", sha)
    verification = proof["verified"]
    cpu_only = proof.get("reference") == "cpu"
    timing = load_report(args.run_dir / "results.json", sha)
    rounds = timing["rounds"]
    baseline = timing.get("baseline", "scalar")
    repeat = timing.get("same_image_control", "scalar-repeat")
    production = timing.get("production_profile")
    if production is None and timing["results"] and all(
            "hipblaslt" in row["timings"] for row in timing["results"].values()):
        production = "hipblaslt"
    profiles = (*settings.values(), repeat)
    if production is not None:
        if cpu_only:
            raise ValueError("CPU-only verification cannot support installed hipBLASLt timings")
        profiles = (*profiles, production)
    if (type(rounds) is not int or rounds < 2 or baseline not in settings.values()
            or len(set(profiles)) != len(profiles)):
        raise ValueError("Invalid timing baseline, profile labels, or round count")
    cases = tuple(dict.fromkeys(args.case or timing["results"]))
    if not cases:
        raise ValueError("No workloads have timing results")
    missing = set(cases) - (verification.keys() & timing["results"].keys())
    if missing:
        cases_without_results = ", ".join(sorted(missing))
        raise ValueError(f"Workloads {cases_without_results} lack matching correctness and timing results")

    if "schedule_pairs" in manifest:
        comparisons = []
        for pair in manifest["schedule_pairs"]:
            before, after = pair["from"], pair["to"]
            if before not in profiles or after not in profiles or before == after or not pair["label"]:
                raise ValueError("Invalid observed-schedule comparison")
            comparisons.append((pair["label"], [(before, after)]))
    else:
        comparisons = list(contrasts(settings, args.by_context))
    if production is not None:
        comparisons.append((f"{production}->{baseline}", [(production, baseline)]))
    if not comparisons:
        raise ValueError("No matched profiles to compare")
    rows = []
    for case in cases:
        samples = read_case(args.run_dir, case, verification[case], timing["results"][case],
                            rounds, profiles, baseline, len(settings), production is not None,
                            manifest["target"], cpu_only=cpu_only)
        control = [(samples[index, baseline], samples[index, repeat]) for index in range(rounds)]
        noise = (distribution([abs(right - left) for left, right in control])["p75"]
                 if all(None not in pair for pair in control) else None)
        rows.extend(describe(case, label, contexts, samples, rounds, noise)
                    for label, contexts in comparisons)

    effect = lambda row: -abs(row["median_pct"]) if row["median_pct"] is not None else math.inf
    keys = {"effect": lambda row: (effect(row), row["case"], row["contrast"]),
            "factor": lambda row: (row["contrast"], row["case"]),
            "case": lambda row: (row["case"], effect(row), row["contrast"])}
    return sorted(rows, key=keys[args.sort])


def display_percent(value, signed=False):
    if value is None:
        return "n/a"
    return f"{value:+.2f}" if signed else f"{value:.2f}"


def render(rows, output_format):
    if output_format == "json":
        print(json.dumps(rows, indent=2, allow_nan=False))
    elif output_format == "tsv":
        writer = csv.DictWriter(sys.stdout, FIELDS, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    else:
        width = max(len(row["contrast"]) for row in rows)
        print(f"{'workload':18} {'contrast':{width}} {'contexts':>8} {'median %':>9} "
              f"{'middle half %':>20} {'A/A %':>8}  signal")
        for row in rows:
            lower = display_percent(row["p25_pct"], signed=True)
            upper = display_percent(row["p75_pct"], signed=True)
            interval = f"{lower} to {upper}"
            print(f"{row['case']:18} {row['contrast']:{width}} {row['contexts']:8} "
                  f"{display_percent(row['median_pct'], signed=True):>9} {interval:>20} "
                  f"{display_percent(row['aa_band_pct']):>8}  {row['signal']}")
        print("Each round averages paired log ratios across matched contexts.")
        print("For interactions, a negative value means the second change made the first more favorable.")
        print("A/A uses the same-image 75th percentile absolute log change, doubled for interactions.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--run-dir", type=Path, required=True,
                        help="directory from gfx90a.py run with verification JSON, timing JSON and TSV files")
    parser.add_argument("--case", action="append", help="include this workload (repeatable)")
    parser.add_argument("--by-context", action="store_true", help="report each fixed configuration separately")
    parser.add_argument("--sort", choices=("effect", "factor", "case"), default="effect")
    parser.add_argument("--limit", type=int, help="display only the first N sorted comparisons")
    parser.add_argument("--format", choices=("table", "tsv", "json"), default="table")
    args = parser.parse_args()
    try:
        if args.limit is not None and args.limit < 1:
            parser.error("--limit must be positive")
        render(analyze(args)[:args.limit], args.format)
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"gfx90a K0 analysis failed. {error}\n")


if __name__ == "__main__":
    main()
