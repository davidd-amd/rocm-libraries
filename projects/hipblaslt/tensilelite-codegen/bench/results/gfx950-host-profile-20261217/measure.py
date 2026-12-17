# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Compare pinned gfx950 generation and object publication on one CPU."""

import argparse
import csv
from hashlib import sha256
import os
from pathlib import Path
from random import Random
from resource import RUSAGE_CHILDREN, getrusage
from statistics import median
import subprocess
from tempfile import TemporaryDirectory
from time import perf_counter_ns


def cpu_ms():
    usage = getrusage(RUSAGE_CHILDREN)
    return (usage.ru_utime + usage.ru_stime) * 1000


def publish(program, case, directory, llvm_bin):
    assembly = directory / "kernel.s"
    obj = directory / "kernel.o"
    hsaco = directory / "kernel.hsaco"
    start = perf_counter_ns()
    start_cpu = cpu_ms()
    subprocess.run([program, "--emit-config", case, "--output", assembly], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    gen_cpu = cpu_ms() - start_cpu
    gen_wall = (perf_counter_ns() - start) / 1e6
    if llvm_bin:
        subprocess.run([llvm_bin / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", assembly, "-o", obj], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run([llvm_bin / "ld.lld", "-shared", "--no-undefined", obj, "-o", hsaco], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    total_wall = (perf_counter_ns() - start) / 1e6
    paths = (assembly, obj, hsaco) if llvm_bin else (assembly,)
    signature = tuple(sha256(path.read_bytes()).hexdigest() for path in paths)
    for path in paths:
        path.unlink()
    return (gen_cpu, gen_wall, total_wall), signature


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", nargs=3, action="append", required=True,
                        metavar=("PROFILE", "EXECUTABLE", "REFERENCE_PROFILE"))
    parser.add_argument("--llvm-bin", type=Path)
    parser.add_argument("--rounds", type=int, default=32)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if len(os.sched_getaffinity(0)) != 1 or args.rounds < 2:
        parser.error("Use taskset for one CPU and at least two rounds")
    programs = {label: Path(path).resolve() for label, path, _ in args.program}
    if len(programs) != len(args.program):
        parser.error("Program labels must be unique")
    references = {label for label, _, baseline in args.program if label == baseline}
    if not all(baseline in references for _, _, baseline in args.program):
        parser.error("Declare each reference profile with its own label as the baseline")
    args.output.mkdir(parents=True, exist_ok=True)
    rng = Random(553950)
    with TemporaryDirectory(dir=args.output) as scratch, (
            args.output / "timings.tsv").open("w") as data, (
            args.output / "parity.tsv").open("w") as parity, (
            args.output / "summary.tsv").open("w") as report:
        work = Path(scratch)
        samples = csv.writer(data, delimiter="\t", lineterminator="\n")
        verified = csv.writer(parity, delimiter="\t", lineterminator="\n")
        summary = csv.writer(report, delimiter="\t", lineterminator="\n")
        metrics = ("generation_cpu_ms", "generation_wall_ms", "complete_wall_ms")
        samples.writerow(("request", "profile", "round", *metrics))
        verified.writerow(("request", "profile", "reference", "assembly_sha256", "elf_sha256", "hsaco_sha256"))
        summary.writerow(("request", "profile", "metric", "median_ms", "p95_ms", "paired_delta_ms"))
        for case in ("k0", "k1"):
            expected = {label: publish(programs[label], case, work, args.llvm_bin)[1]
                        for label, _, baseline in args.program if label == baseline}
            for label, _, baseline in args.program:
                verified.writerow((case, label, baseline, *expected[baseline]))
            order = args.program.copy()
            measured = {label: [] for label, _, _ in args.program}
            for turn in range(-3, args.rounds):
                rng.shuffle(order)
                for label, _, baseline in order:
                    timing, signature = publish(programs[label], case, work, args.llvm_bin)
                    if signature != expected[baseline]:
                        raise ValueError(f"{case} {label} differs from {baseline}: {signature}")
                    if turn >= 0:
                        samples.writerow((case, label, turn + 1, *(f"{x:.3f}" for x in timing)))
                        measured[label].append(timing)
                data.flush()
            for label, _, baseline in args.program:
                for index, metric in enumerate(metrics):
                    differences = [end[index] - start[index]
                                   for start, end in zip(measured[baseline], measured[label], strict=True)]
                    values = sorted(row[index] for row in measured[label])
                    tail = values[(95 * len(values) + 99) // 100 - 1]
                    summary.writerow((case, label, metric, *(f"{x:.3f}"
                                      for x in (median(values), tail, median(differences)))))
            report.flush()


if __name__ == "__main__":
    main()
