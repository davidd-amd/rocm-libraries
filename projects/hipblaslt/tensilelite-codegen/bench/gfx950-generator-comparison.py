#!/usr/bin/env python3
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Measure gfx950 CLI and API generation and report the linked source inventory."""

import argparse
import csv
import json
import os
from pathlib import Path
from random import Random
from shlex import split
from statistics import median
from subprocess import check_output, run
from tempfile import TemporaryDirectory
from time import perf_counter_ns

from pygments import lex
from pygments.lexers import CppLexer
from pygments.token import Comment

CASES = ("k0", "k1", "k0-16x16")
API_DRIVER = Path(__file__).with_name("gfx950-generation-api.cpp").resolve()


def link_arguments(build, target):
    return [split(line) for line in
            (build / "CMakeFiles" / f"{target}.dir/link.txt").read_text().splitlines()]


def object_dependencies(build, target):
    pending = [target]
    seen_targets = set()
    objects = set()
    while pending:
        name = pending.pop()
        if name in seen_targets:
            continue
        seen_targets.add(name)
        for command in link_arguments(build, name):
            for word in command:
                path = Path(word)
                if path.is_absolute() or word.startswith("-"):
                    continue
                if path.suffix == ".o":
                    objects.add(path)
                if path.suffix == ".a" and path.name.startswith("lib"):
                    library = path.stem.removeprefix("lib")
                    if (build / "CMakeFiles" / f"{library}.dir/link.txt").is_file():
                        pending.append(library)
    return objects


def code_lines(source):
    line = 0
    lines = set()
    for token, value in lex(source.read_text(), CppLexer(stripnl=False, ensurenl=False)):
        if token not in Comment or token in Comment.Preproc or token in Comment.PreprocFile:
            lines.update(line + offset for offset, text in enumerate(value.split("\n")) if text.strip())
        line += value.count("\n")
    return len(lines)


def inventory(source, build, target):
    files = set()
    for obj in object_dependencies(build, target):
        dependencies = (build / obj.with_suffix(".o.d")).read_text().split(": ", 1)[1]
        paths = dependencies.replace("\\\n", " ").split()
        for name in paths:
            path = (build / name).resolve()
            if path.is_relative_to(source):
                files.add(path.relative_to(source))
            if path.parent == build and path.name == "tile-count-gfx950-bitcode.hpp":
                files.update(map(Path, ("app/device-tile-count.cpp", "cmake/embed-bitcode.cmake")))
    for path in sorted(files):
        role = "application" if path.parts[0] in {"app", "main.cpp"} else "library"
        if path.suffix == ".cmake":
            role = "generation-tool"
        yield path, role, code_lines(source / path)


def build_api_driver(source, build, target, scratch):
    entries = json.loads((build / "compile_commands.json").read_text())
    target_link = link_arguments(build, target)[0]
    original = next(path for path in target_link if path.endswith("/main.cpp.o"))
    compiler = next(entry for entry in entries if entry.get("output") == original
                    or entry["command"].endswith(f"-o {original} -c {source / 'main.cpp'}"))
    command = split(compiler["command"])
    command[command.index("-o") + 1] = str(scratch / "api.o")
    command[command.index("-c") + 1] = str(API_DRIVER)
    command.extend(("-I", str(source)))
    run(command, cwd=compiler["directory"], check=True)
    target_link[target_link.index(original)] = str(scratch / "api.o")
    executable = scratch / "generation-api"
    target_link[target_link.index("-o") + 1] = str(executable)
    run(target_link, cwd=build, check=True)
    return executable


def write_table(path, header, rows):
    with path.open("w") as output:
        writer = csv.writer(output, delimiter="\t", lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", nargs=4, action="append", required=True,
                        metavar=("LABEL", "SOURCE", "BUILD", "TARGET"))
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=32)
    parser.add_argument("--llvm-mc", type=Path, required=True)
    parser.add_argument("--ld-lld", type=Path, required=True)
    args = parser.parse_args()
    if len(os.sched_getaffinity(0)) != 1 or args.rounds < 1:
        parser.error("Pin the process to one CPU and use at least one timing round")
    args.output.mkdir(parents=True, exist_ok=True)
    definitions = [(label, Path(source).resolve(), Path(build).resolve(), target)
                   for label, source, build, target in args.build]
    write_table(args.output / "inventory.tsv", ("variant", "file", "role", "code_lines"),
                ((label, path, role, count) for label, source, build, target in definitions
                 for path, role, count in inventory(source, build, target)))
    samples = []
    with TemporaryDirectory() as directory:
        scratch = Path(directory)
        programs = {}
        references = {}
        actions = []
        for label, source, build, target in definitions:
            folder = scratch / label
            folder.mkdir()
            programs[label] = (build / target, build_api_driver(source, build, target, folder))
            for case in CASES:
                reference = folder / f"{case}.s"
                run([programs[label][0], "--emit-config", case, "--output", reference], check=True)
                references[label, case] = (reference, reference.read_bytes())
                actions.append((label, case))
            run([programs[label][1], "--verify-sequence",
                 *(references[label, case][0] for case in CASES)], check=True)
        rng = Random(20261217)
        output = scratch / "timed.s"
        obj = scratch / "timed.o"
        code_object = scratch / "timed.hsaco"
        for trial in range(-3, args.rounds):
            rng.shuffle(actions)
            for label, case in actions:
                _, expected = references[label, case]
                start = perf_counter_ns()
                run([programs[label][0], "--emit-config", case, "--output", output], check=True)
                generated = perf_counter_ns()
                run([args.llvm_mc, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                     "-filetype=obj", output, "-o", obj], check=True)
                assembled = perf_counter_ns()
                run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", code_object], check=True)
                linked = perf_counter_ns()
                if output.read_bytes() != expected:
                    raise ValueError(f"{label} {case} differs from its starting bytes")
                output.unlink()
                if trial >= 0:
                    samples.extend(((label, case, "cli", generated - start),
                                    (label, case, "assemble", assembled - generated),
                                    (label, case, "link", linked - assembled),
                                    (label, case, "code-object", linked - start)))
        rng.shuffle(actions)
        for label, case in actions:
            reference, _ = references[label, case]
            times = check_output([programs[label][1], case, reference, str(args.rounds)], text=True)
            values = list(map(int, times.splitlines()))
            if len(values) != args.rounds:
                raise ValueError(f"{label} {case} emitted an unexpected sample count")
            samples.extend((label, case, "api", value) for value in values)
    write_table(args.output / "samples.tsv", ("variant", "request", "entry", "wall_ns"), samples)
    summaries = []
    for label, case in sorted(actions):
        for entry in ("cli", "api", "assemble", "link", "code-object"):
            values = sorted(elapsed for name, request, kind, elapsed in samples
                            if (name, request, kind) == (label, case, entry))
            tail = values[(95 * len(values) + 99) // 100 - 1]
            summaries.append((label, case, entry, len(values), median(values) / 1e6, tail / 1e6))
    write_table(args.output / "timings.tsv", ("variant", "request", "entry", "rounds",
                                             "median_ms", "p95_ms"), summaries)


if __name__ == "__main__":
    main()
