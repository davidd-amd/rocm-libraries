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
SOURCE = Path(__file__).resolve().parent.parent


def experiments_for(target, layouts, base_tiles_only):
    for kernel, tile in (("k0", 32), ("k1", 16)):
        if target == "gfx1250":
            shapes = ((1, 1),) if base_tiles_only else ((1, 1), (2, 1), (1, 2), (2, 2))
            for a, b in shapes:
                rows, columns = tile * a, tile * b
                config = kernel if a == b == 1 else f"{kernel}-{rows}x{columns}-wmma32"
                for depth in ((0, 1, 2) if config == kernel else (1, 2)):
                    for layout in layouts:
                        yield config, layout, depth, rows, columns
        else:
            for layout in layouts:
                yield kernel, layout, None, tile, tile
    if target == "gfx950" and not base_tiles_only:
        for layout in layouts:
            for depth in (0, 1, 2):
                yield "k0-64x64-256-mfma32", layout, depth, 64, 64


def verify_layout(args, experiment):
    config, layout, prefetch, rows, columns = experiment
    kernel = config.partition("-")[0]
    output = args.output / f"{config}-{layout}-p{prefetch if prefetch is not None else 'default'}"
    output.mkdir()
    artifacts = tuple(output / f"kernel.{suffix}" for suffix in ("s", "o", "hsaco"))
    repeat = tuple(output / f"repeat.{suffix}" for suffix in ("s", "o", "hsaco"))
    command = [args.generator, "--emit-config", config, "--target", args.target]
    options = ("--operand-layout", layout)
    if args.precision:
        ab, cd = args.precision
        if ab == "bf16":
            options += ("--ab-format", ab)
        if cd != "f32":
            options += ("--cd-format", cd)
    if prefetch is not None:
        options = ("--prefetch", str(prefetch), *options)
    for images in (artifacts, repeat):
        k0_benchmark.publish_image(command, args.llvm_bin, args.target, images, generator_options=options)
    hashes = tuple(k0_benchmark.digest(path) for path in artifacts)
    if hashes != tuple(k0_benchmark.digest(path) for path in repeat):
        raise ValueError(f"{output.name} produced different bytes on a second build")

    if args.target == "gfx1250":
        tile = 32 if kernel == "k0" else 16
        k0_benchmark.verify_gfx1250_staging(artifacts[0].read_text(), "scalar", prefetch, kernel,
                                            a_fragments=rows // tile, b_fragments=columns // tile)

    if kernel == "k0":
        threads = 128 if args.target in k0_benchmark.WAVE32_TARGETS else 256
        geometry = {"macro_tile": [rows, columns], "threads": threads}
        reference = k0_benchmark.metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
        k0_benchmark.inspect_image(args.llvm_bin, artifacts[-1], reference, args.target,
                                   geometry=geometry if config != "k0" else None, prefetch=prefetch)
        symbol = reference["kernel"]["name"]
        replay_options = [str(threads), str(rows), str(columns), layout]
        expected, negative = 5, 0
    else:
        expected_lds = 0 if args.target == "gfx1250" else None
        symbol, _ = k1_benchmark.linked_abi(args.llvm_bin, artifacts[-1], args.target, expected_lds=expected_lds)
        replay_options = [layout]
        if args.target == "gfx1250" or args.precision:
            replay_options.append(f"{rows}x{columns}")
        expected, negative = 12, 4
    if args.precision:
        replay_options.extend(args.precision)
    replay = [args.runner, args.sim, artifacts[-1], symbol, f"--{kernel}-operand-layout",
              args.target, *replay_options]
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
    parser.add_argument("--target", choices=k0_benchmark.TARGETS, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--layout", choices=LAYOUTS, action="append",
                        help="select a stored layout, repeat to select multiple layouts")
    parser.add_argument("--base-tiles-only", action="store_true",
                        help="limit verification to the base K0 and K1 tile shapes")
    parser.add_argument("--precision", nargs=2, metavar=("AB", "CD"),
                        help="optional A/B and C/D storage formats")
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    if args.precision and (args.precision[0] not in ("f16", "bf16")
                           or args.precision[1] not in ("f32", "f16", "bf16")):
        parser.error("--precision expects A/B f16 or bf16, and C/D f32, f16 or bf16")
    layouts = tuple(dict.fromkeys(args.layout)) if args.layout else LAYOUTS
    experiments = tuple(experiments_for(args.target, layouts, args.base_tiles_only))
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
