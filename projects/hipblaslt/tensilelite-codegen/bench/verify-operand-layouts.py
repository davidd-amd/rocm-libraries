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
ORIGAMI_LAYOUTS = ("default", *LAYOUTS)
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
                        yield config, layout, depth, rows, columns, 32
        else:
            for layout in layouts:
                yield kernel, layout, None, tile, tile, 32
    if target == "gfx950" and not base_tiles_only:
        for layout in layouts:
            for depth in (0, 1, 2):
                yield "k0-64x64-256-mfma32", layout, depth, 64, 64, 32


def origami_experiments(layouts):
    for geometry in k0_benchmark.K0_ORIGAMI_TILES:
        rows, columns = geometry["macro_tile"]
        for prefetch in (0, 1, 2):
            for layout in layouts:
                yield f"k0-{rows}x{columns}-256-mfma32", layout, prefetch, rows, columns, 32


def large_origami_experiments(layouts):
    for geometry in k0_benchmark.K0_ORIGAMI_LARGE_TILES:
        rows, columns = geometry["macro_tile"]
        tile_layouts = layouts or (ORIGAMI_LAYOUTS if {rows, columns} == {64, 256} else ("default",))
        for layout in tile_layouts:
            yield f"k0-{rows}x{columns}-256-mfma32", layout, 2, rows, columns, 32


def gfx942_deep_experiments(layouts):
    for geometry in k0_benchmark.K0_GFX942_DEEP_TILES:
        rows, columns = geometry["macro_tile"]
        depth = geometry["depth_u"]
        for layout in layouts:
            yield f"k0-{rows}x{columns}-256-mfma16-depth{depth}", layout, 2, rows, columns, depth


def verify_layout(args, experiment):
    config, layout, prefetch, rows, columns, depth = experiment
    kernel = config.partition("-")[0]
    output = args.output / f"{config}-{layout}-p{prefetch if prefetch is not None else 'default'}"
    output.mkdir()
    artifacts = tuple(output / f"kernel.{suffix}" for suffix in ("s", "o", "hsaco"))
    repeat = tuple(output / f"repeat.{suffix}" for suffix in ("s", "o", "hsaco"))
    command = [args.generator, "--emit-config", config, "--target", args.target]
    options = () if layout == "default" else ("--operand-layout", layout)
    ab, cd = args.precision or ("f16", "f32")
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
    for path in repeat:
        path.unlink()

    if args.target == "gfx1250":
        tile = 32 if kernel == "k0" else 16
        k0_benchmark.verify_gfx1250_staging(artifacts[0].read_text(), "scalar", prefetch, kernel,
                                            a_fragments=rows // tile, b_fragments=columns // tile)

    if kernel == "k0":
        threads = 128 if args.target in k0_benchmark.WAVE32_TARGETS else 256
        geometry = {"macro_tile": [rows, columns], "threads": threads}
        reference = k0_benchmark.metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
        if args.gfx942_deep_tiles:
            geometry["depth_u"] = depth
            types = {"A": ab, "B": ab, "C": cd, "D": cd}
            reference["args"] = [{**field, "value_type": types[field["name"]]}
                                 if field["name"] in types else field for field in reference["args"]]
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
    parser.add_argument("--layout", choices=ORIGAMI_LAYOUTS, action="append",
                        help="select a stored layout, repeat to select multiple layouts")
    tiles = parser.add_mutually_exclusive_group()
    tiles.add_argument("--origami-tiles", action="store_true",
                       help="verify gfx950 256-thread MFMA32 tiles with up to four fragments per axis")
    tiles.add_argument("--origami-large-tiles", action="store_true",
                       help="verify gfx950 256-thread MFMA32 tiles with more than four fragments on one axis")
    tiles.add_argument("--gfx942-deep-tiles", action="store_true",
                       help="verify gfx942 256-thread MFMA16 tiles with DepthU 64 or 128")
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
    if (args.origami_tiles or args.origami_large_tiles) and (
            args.target != "gfx950" or args.base_tiles_only or args.precision):
        parser.error("Origami verification requires gfx950 and the default precision")
    if args.gfx942_deep_tiles and (args.target != "gfx942" or args.base_tiles_only):
        parser.error("--gfx942-deep-tiles requires gfx942")
    default_layouts = ORIGAMI_LAYOUTS if args.origami_tiles or args.gfx942_deep_tiles else LAYOUTS
    layouts = tuple(dict.fromkeys(args.layout)) if args.layout else default_layouts
    if args.origami_tiles:
        experiments = tuple(origami_experiments(layouts))
    elif args.origami_large_tiles:
        experiments = tuple(large_origami_experiments(layouts if args.layout else ()))
    elif args.gfx942_deep_tiles:
        experiments = tuple(gfx942_deep_experiments(layouts))
    else:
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
