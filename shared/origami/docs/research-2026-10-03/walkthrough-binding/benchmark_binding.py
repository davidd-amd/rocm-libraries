"""Reproduce the bounded host-phase experiment; no Origami library or GPU is used."""

import csv
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import tempfile
import time

HERE = Path(__file__).resolve().parent
NAMES = ["RRR", "RRS", "RSR", "RSS", "SRR", "SRS", "SSR", "SSS",
         "prepared_runtime", "cached_runtime"]
FLAGS = ["-std=c++17", "-O3", "-ffp-contract=off", "-Wall", "-Wextra", "-Werror", "-pedantic"]


def source_hashes():
    return {name: hashlib.sha256((HERE / name).read_bytes()).hexdigest()
            for name in ("bindings.hpp", "example.cpp", "variant.cpp", "benchmark.cpp", "benchmark_binding.py")}


def table(evidence):
    if evidence["source_sha256"] != source_hashes():
        raise ValueError("Benchmark sources changed; rerun the benchmark before rendering")
    raw = (HERE / "benchmark-raw.csv").read_bytes()
    if hashlib.sha256(raw).hexdigest() != evidence["raw_sha256"]:
        raise ValueError("Raw benchmark data changed")
    rows = list(csv.DictReader(io.StringIO(raw.decode())))
    if len(rows) != 135 or len(evidence["timings"]) != 15:
        raise ValueError("Unexpected benchmark dimensions")
    for summary in evidence["timings"]:
        values = [float(row["ns_per_evaluation"]) for row in rows
                  if row["scenario"] == summary["scenario"] and row["variant"] == summary["variant"]]
        if len(values) != 9 or (min(values), statistics.median(values), max(values)) != (
                summary["min"], summary["median"], summary["max"]):
            raise ValueError("Summary differs from raw benchmark data")
    lines = ["| Scenario | Binding (H/C/P) | Median ns/evaluation | Min–max ns/evaluation |",
             "| --- | --- | ---: | ---: |"]
    for row in evidence["timings"]:
        lines.append(f'| {row["scenario"]} | {row["variant"]} | {row["median"]:.3f} | '
                     f'{row["min"]:.3f}–{row["max"]:.3f} |')
    lines += ["", "| Variant | Object text bytes (`size`) | Median compile seconds (3 runs) |",
              "| --- | ---: | ---: |"]
    for row in evidence["builds"]:
        lines.append(f'| {row["variant"]} | {row["text_bytes"]} | {statistics.median(row["seconds"]):.3f} |')
    return "\n".join(lines)


def main():
    cpu = min(os.sched_getaffinity(0))
    commands = []

    def run(command):
        commands.append(command)
        return subprocess.run(command, cwd=HERE, check=True, capture_output=True, text=True).stdout

    compiler = run(["g++", "--version"]).splitlines()[0]
    builds = [{"variant": name, "seconds": []} for name in NAMES]
    with tempfile.TemporaryDirectory(prefix="origami-binding-") as temporary:
        output = Path(temporary)
        objects = [output / f"variant-{mask}.o" for mask in range(10)]
        randomizer = random.Random(20261003)
        for repetition in range(3):
            order = list(range(10))
            randomizer.shuffle(order)
            for mask in order:
                begin = time.perf_counter()
                run(["g++", *FLAGS, f"-DVARIANT_MASK={mask}", f"-DVARIANT_NAME=batch_{mask}",
                     "-c", "variant.cpp", "-o", str(objects[mask])])
                builds[mask]["seconds"].append(time.perf_counter() - begin)
        for mask, path in enumerate(objects):
            builds[mask]["text_bytes"] = int(run(["size", str(path)]).splitlines()[1].split()[0])
        run(["g++", *FLAGS, "example.cpp", "-o", str(output / "example")])
        correctness = run([str(output / "example")])
        run(["g++", *FLAGS, "benchmark.cpp", *map(str, objects), "-o", str(output / "benchmark")])
        raw = run(["taskset", "-c", str(cpu), str(output / "benchmark"), "8192", "9"])
    rows = list(csv.DictReader(io.StringIO(raw)))
    timings = []
    for scenario in ("varying_problem", "fixed_problem"):
        for name in NAMES:
            values = [float(row["ns_per_evaluation"]) for row in rows
                      if row["scenario"] == scenario and row["variant"] == name]
            if values:
                if len(values) != 9:
                    raise ValueError("Missing timing rounds")
                timings.append({"scenario": scenario, "variant": name,
                                "median": statistics.median(values), "min": min(values), "max": max(values)})
    evidence = {
        "compiler": compiler, "platform": platform.platform(), "cpu_affinity": cpu,
        "cpu_model": next(line.split(":", 1)[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                          if line.startswith("model name")),
        "flags": FLAGS, "batch_size": 256, "repetitions": 8192, "rounds": 9,
        "warmups": 32, "random_seed": 20261003, "measured_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "source_sha256": source_hashes(), "raw_sha256": hashlib.sha256(raw.encode()).hexdigest(),
        "correctness": correctness, "timings": timings, "builds": builds, "commands": commands,
    }
    (HERE / "benchmark-raw.csv").write_text(raw)
    (HERE / "benchmark-results.json").write_text(json.dumps(evidence, indent=2) + "\n")
    print(table(evidence))


if __name__ == "__main__":
    main()
