# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build alternate operand layouts twice and verify them in functional rocJitsu."""

import argparse
import csv
import os
from concurrent.futures import ThreadPoolExecutor
from importlib import import_module
from pathlib import Path
import subprocess

k0_benchmark = import_module("gfx90a")
k1_benchmark = import_module("gfx90a-k1")

LAYOUTS = ("a-free", "b-k", "a-free-b-k")
TARGETS = ("gfx90a", "gfx942", "gfx950", "gfx1100")
SOURCE = Path(__file__).resolve().parent.parent


def verify_layout(args, experiment):
    config, layout, prefetch = experiment
    kernel = "k1" if config == "k1" else "k0"
    output = args.output / f"{config}-{layout}-p{prefetch if prefetch is not None else 'default'}"
    output.mkdir()
    artifacts = tuple(output / f"kernel.{suffix}" for suffix in ("s", "o", "hsaco"))
    repeat = tuple(output / f"repeat.{suffix}" for suffix in ("s", "o", "hsaco"))
    command = [args.generator, "--emit-config", config, "--target", args.target]
    options = ("--operand-layout", layout)
    if prefetch is not None:
        options = ("--prefetch", str(prefetch), *options)
    for images in (artifacts, repeat):
        k0_benchmark.publish_image(command, args.llvm_bin, args.target, images, generator_options=options)
    hashes = tuple(k0_benchmark.digest(path) for path in artifacts)
    if hashes != tuple(k0_benchmark.digest(path) for path in repeat):
        raise ValueError(f"{output.name} produced different bytes on a second build")

    replay_options = []
    if kernel == "k0":
        shape = 64 if config != "k0" else 32
        threads = 128 if args.target == "gfx1100" else 256
        geometry = {"macro_tile": [shape, shape], "threads": threads}
        reference = k0_benchmark.metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
        k0_benchmark.inspect_image(args.llvm_bin, artifacts[-1], reference, args.target,
                                   geometry=geometry if shape == 64 else None, prefetch=prefetch)
        symbol = reference["kernel"]["name"]
        replay_options = [str(threads), str(shape), str(shape)]
        expected, negative = 5, 0
    else:
        symbol, _ = k1_benchmark.linked_abi(args.llvm_bin, artifacts[-1], args.target)
        expected, negative = 12, 4
    replay = [args.runner, args.sim, artifacts[-1], symbol, f"--{kernel}-operand-layout",
              args.target, *replay_options, layout]
    result = subprocess.run(replay, env=dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1"),
                            capture_output=True, text=True, timeout=180)
    log = output / "replay.log"
    log.write_text(result.stdout + result.stderr)
    if (result.returncode or result.stdout.count(" matched ") != expected
            or result.stdout.count("rejected in the second record only") != negative):
        raise ValueError(f"{output.name} did not pass all replay checks. See {log}")
    return (args.target, config, layout, prefetch if prefetch is not None else "default",
            *hashes, expected, negative)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generator", type=Path, required=True)
    parser.add_argument("--llvm-bin", type=Path, required=True)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--sim", type=Path, required=True)
    parser.add_argument("--target", choices=TARGETS, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    experiments = [(kernel, layout, None) for kernel in ("k0", "k1") for layout in LAYOUTS]
    if args.target == "gfx950":
        experiments.extend(("k0-64x64-256-mfma32", layout, depth)
                           for layout in LAYOUTS for depth in (0, 1, 2))
    try:
        args.output.mkdir(parents=True)
        with ThreadPoolExecutor(args.jobs) as pool:
            results = list(pool.map(lambda item: verify_layout(args, item), experiments))
        if len({row[6] for row in results}) != len(experiments):
            raise ValueError("Different layout configurations produced identical linked images")
        with (args.output / "results.tsv").open("w") as receipt:
            writer = csv.writer(receipt, delimiter="\t", lineterminator="\n")
            writer.writerow(("target", "config", "layout", "prefetch", "assembly_sha256",
                             "object_sha256", "hsaco_sha256", "correctness_launches", "negative_controls"))
            writer.writerows(results)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Operand-layout verification failed. {error}\n")
    print(f"{args.target}: {len(results)} distinct images, {sum(row[7] for row in results)} correctness launches")


if __name__ == "__main__":
    main()
