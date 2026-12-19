# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build linked K1 images and their paired benchmark manifest without a GPU."""

import argparse
from itertools import product
import json
import os
from pathlib import Path
import subprocess
import sys

from gfx90a import BENCH, SOURCE, TARGETS, WAVE32_TARGETS, WIDE_OPERAND, build_toolchain, checked, commit_id, source_metadata


TILES = ("16x16", "32x16", "16x32", "32x32")


def profile_requests(target, tiles, stage, prefetch):
    for tile in tiles:
        if target == "gfx1250":
            for depth in prefetch:
                if depth != 0 or (tile == "16x16" and stage == "scalar"):
                    yield tile, depth
        elif tile != "16x16":
            for depth in prefetch:
                yield tile, depth
        else:
            yield tile, None


def build_matrix(args):
    revision, dirty = source_metadata(args.source_commit)
    llvm = args.llvm_bin or args.rocm / "lib/llvm/bin"
    config = args.llvm_config or llvm / "llvm-config"
    stages = tuple(dict.fromkeys(args.staging or ("scalar",)))
    tiles = tuple(dict.fromkeys(args.tile or ("16x16",)))
    depths = tuple(dict.fromkeys(args.prefetch or (0, 1, 2)))
    lto_modes = tuple(dict.fromkeys(args.lto or (("off",) if args.target == "gfx1100" else ("off", "on"))))
    levels = tuple(dict.fromkeys(args.backend_opt or (2, 1)))
    rounding_modes = ("off", "on") if args.compare_round64 else ("off",)
    toolchain = build_toolchain(args, llvm, config, device_clang="on" in lto_modes)
    profiles = {}
    for opt, lto, stage, rounding in product(levels, lto_modes, stages, rounding_modes):
        requests = tuple(profile_requests(args.target, tiles, stage, depths))
        if not requests:
            continue
        label = f"o{opt}-lto-{lto}"
        variant = "-round64" if rounding == "on" else ""
        label += variant
        tree = (args.build_dir or args.output / "build") / f"{stage}-o{opt}-{lto}{variant}"
        checked("cmake", "-S", SOURCE, "-B", tree, "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_CXX_COMPILER={args.compiler}", "-DBUILD_TESTING=OFF",
                "-DTL_ENABLE_LLVM_ORDINARY=ON", "-DTL_ENABLE_LLVM_LDS_PILOT=ON",
                f"-DTL_LLVM_CONFIG={config}", f"-DTL_LLVM_DEVICE_CLANG={llvm / 'clang++'}",
                f"-DTL_LLVM_BACKEND_OPT_LEVEL={opt}", f"-DTL_ENABLE_LLVM_LTO={lto.upper()}",
                f"-DTL_LLVM_GFX1250_K1_STAGING={stage}",
                f"-DTL_LLVM_K1_64BIT_TILE_ROUNDING={rounding.upper()}")
        checked("cmake", "--build", tree, "--target", "generator-llvm-ordinary", "--parallel", str(args.jobs))
        for tile, depth in requests:
            rows, columns = tile.split("x")
            name = label if depth is None else f"{stage}-{tile}-p{depth}-{label}"
            arm = args.output / name
            options = [] if depth is None else [
                "--prefetch", str(depth), "--staging", stage, "--tile-rows", rows, "--tile-columns", columns,
            ]
            checked(sys.executable, BENCH / "gfx90a-k1.py", "--generator", tree / "generator-llvm-ordinary",
                    "--target", args.target, "--rocm", args.rocm, "--llvm-bin", llvm,
                    "--build-only", "--generation-rounds", str(args.generation_rounds),
                    "--output", arm, *options)
            receipt = json.loads((arm / "verification.json").read_text())
            profile = {"file": f"{name}/k1.hsaco", "sha256": receipt["code_object_sha256"],
                       "backend_opt": opt, "lto": lto}
            if args.compare_round64:
                profile["tile_rounding"] = "64-bit" if rounding == "on" else "default"
            for key in ("assembly_sha256", "object_sha256", "generator_sha256", "lds_bytes", "staging", "prefetch",
                        "tile_rows", "tile_columns", "workgroup_threads", "generation"):
                if key in receipt:
                    profile[key] = receipt[key]
            profiles[name] = profile
    baseline = args.baseline or next(iter(profiles), None)
    if len(profiles) < 2 or baseline not in profiles:
        raise ValueError("Select at least two K1 profiles and a baseline in the built matrix")
    manifest = {"version": 1, "target": args.target, "source_commit": revision, "source_dirty": dirty,
                "toolchain": toolchain, "baseline": baseline, "profiles": profiles}
    path = args.output / "manifest.json"
    path.write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Built {len(profiles)} {args.target} K1 images in {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=TARGETS, required=True)
    parser.add_argument("--output", type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--build-dir", type=lambda value: Path(value).resolve())
    parser.add_argument("--rocm", type=Path, default=Path(os.environ.get("ROCM_PATH", "/opt/rocm")))
    parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--llvm-bin", type=Path)
    parser.add_argument("--llvm-config", type=Path)
    parser.add_argument("--source-commit", type=commit_id, help="full Git commit for a source archive")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--generation-rounds", type=int, default=2)
    parser.add_argument("--backend-opt", type=int, choices=(1, 2), action="append")
    parser.add_argument("--lto", choices=("off", "on"), action="append")
    parser.add_argument("--staging", choices=("scalar", *WIDE_OPERAND), action="append",
                        help="gfx1250 operand staging. Prefetch 0 supports scalar 16x16 only.")
    parser.add_argument("--prefetch", type=int, choices=(0, 1, 2), action="append")
    parser.add_argument("--tile", choices=TILES, action="append")
    parser.add_argument("--baseline", help="profile name for the same-image timing control")
    parser.add_argument("--compare-round64", action="store_true",
                        help="build matching K1 images with 64-bit tile rounding enabled and disabled")
    args = parser.parse_args()
    cdna = args.target not in WAVE32_TARGETS
    if args.target != "gfx1250" and args.staging:
        parser.error("explicit staging requires gfx1250")
    if not cdna and args.target != "gfx1250" and (args.prefetch or args.tile):
        parser.error("explicit tile and prefetch settings require CDNA or gfx1250")
    if cdna and args.prefetch and not any(tile != "16x16" for tile in (args.tile or ())):
        parser.error("explicit CDNA prefetch requires an expanded K1 tile")
    if args.target == "gfx1100" and args.lto and "on" in args.lto:
        parser.error("gfx1100 requires device LTO off")
    if args.jobs < 1 or args.generation_rounds < 2:
        parser.error("use at least one build job and two generation rounds")
    try:
        build_matrix(args)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"K1 matrix build failed. {error}\n")


if __name__ == "__main__":
    main()
