# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify approved gfx1250 StaticGrid routes in the pinned 96-CU Equality catalog."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import assemble


ROUTES = (
    (30, 256, 48, [128, 24, 128, 64], 0, "128x24"),
    (39, 85, 44, [64, 24, 128, 192], 696320, "64x32"),
    (39, 128, 45, [64, 24, 128, 192], 0, "64x32"),
)
ABI = "standalone-v3-216"


def emitter(args, catalog, output):
    return [args.program, "--emit-k0-yaml", catalog, "--output", output]


def options(index, grid, abi=ABI):
    return ["--solution-index", str(index), "--launch-abi", abi, "--static-grid", str(grid)]


def check_route(args, work, route):
    index, grid, config_id, shape, workspace, prefix = route
    name = f"k0-{prefix}-wmma32-static-row{index}-grid{grid}-compact"
    discovered = subprocess.check_output(
        [args.program, "--inspect-k0-yaml", args.catalog, "--static-grid", str(grid)], text=True)
    report = json.loads(discovered)
    accepted = [row for row in report["solutions"] if row["status"] == "accepted"]
    if report["architecture"] != "gfx1250" or len(accepted) != 1 or report["summary"]["rejected"] != 120:
        raise ValueError(f"Grid{grid} must select exactly one of the 121 pinned solutions")
    selected = accepted[0]
    expected = {
        "solution_index": index, "configuration_index": config_id, "configuration": name,
        "exact_problem": shape, "static_grid": grid, "workspace_bytes": workspace,
        "launch_abi": ABI, "requires_explicit_launch_abi": True,
        "kernarg_abi_version": 3, "kernarg_bytes": 216, "argument_fields": 41,
        "macro_tile": [64, 32], "matrix_instruction": [16, 16, 32], "workgroup_size": 128,
        "depth_u": 64, "prefetch_global_read": 2,
        "a_contiguous_axis": "M", "b_contiguous_axis": "K", "ab_format": "f16", "cd_format": "f16",
    }
    if any(selected.get(key) != value for key, value in expected.items()):
        raise ValueError(f"Grid{grid} inspection returned {selected}")

    reference = work / f"grid{grid}-named.s"
    first = work / f"grid{grid}-yaml.s"
    explicit_target = work / f"grid{grid}-yaml-explicit-target.s"
    subprocess.run([args.program, "--emit-config", name, "--target", "gfx1250",
                    "--output", reference], check=True)
    subprocess.run([*emitter(args, args.catalog, first), *options(index, grid)], check=True)
    subprocess.run([args.program, "--emit-k0-yaml", args.catalog, "--target", "gfx1250",
                    "--output", explicit_target, *options(index, grid)], check=True)
    for source in (first, explicit_target, reference):
        obj, image = source.with_suffix(".o"), source.with_suffix(".hsaco")
        assemble(args, source, obj, target="gfx1250")
        subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
        for suffix in (".s", ".o", ".hsaco"):
            require_equal_bytes(first.with_suffix(suffix).read_bytes(), source.with_suffix(suffix).read_bytes(),
                                f"row {index} Grid{grid} preserves named {suffix}")
    image = first.with_suffix(".hsaco")
    notes = subprocess.check_output([args.llvm_readobj, "--notes", image], text=True)
    metadata = metadata_contract(notes)
    if (metadata["version"] != 3 or len(metadata["args"]) != 41
            or metadata["kernel"]["kernarg_segment_size"] != "216"
            or metadata["kernel"]["max_flat_workgroup_size"] != "128"):
        raise ValueError(f"Grid{grid} generated invalid linked launch metadata")
    print(f"row {index} Grid{grid} matches the named code object, SHA-256 {sha256(image.read_bytes()).hexdigest()}")


def check_rejections(args, work):
    output = work / "rejected.s"
    base = emitter(args, args.catalog, output)
    wrong_grid = ((30, 85, 39), (30, 128, 39), (39, 256, 30), (38, 256, 30), (40, 256, 30))
    checks = [
        ([*base, *options(index, grid)], f"Grid{grid} requires Equality solution {required}")
        for index, grid, required in wrong_grid
    ]
    checks.extend((
        ([*base, "--solution-index", "30", "--launch-abi", ABI], "K0 launch ABI must be"),
        ([*base, "--static-grid", "256", "--launch-abi", ABI], "requires an explicit solution index"),
        ([*base, "--static-grid", "256", "--solution-index", "30"], "standalone-v3-216"),
        ([*base, *options(30, 256, "standalone-v3-176")], "standalone-v3-216"),
        ([*base, *options(30, 96)], "must be 85, 128 or 256"),
        ([*base, *options(30, 256), "--stream-k-parts", "2"], "no other overrides"),
        ([*base, *options(30, 256), "--narrow-split-workspace", "2"], "no other overrides"),
        ([*base, *options(30, 256), "--scheduler", "max-ilp"], "no other overrides"),
        ([args.program, "--emit-k0-yaml", args.catalog, "--target", "gfx950", "--output", output,
          *options(30, 256)], "no other overrides"),
    ))
    original = args.catalog.read_bytes()
    for label, before, after in (
        ("uid", b"0uZr0wJElzbp", b"0uZr0wJElzbq"),
        ("shape", b"[128, 24, 128, 64]", b"[128, 24, 128, 65]"),
        ("digest", b"CUCount: 96", b"CUCount: 95"),
    ):
        if original.count(before) != 1:
            raise ValueError(f"mutation control {label} must change exactly one field")
        edited = work / f"edited-{label}.yaml"
        edited.write_bytes(original.replace(before, after))
        checks.append(([*emitter(args, edited, output), *options(30, 256)], "pinned 96-CU HHS Equality catalog"))
        checks.append(([args.program, "--inspect-k0-yaml", edited, "--static-grid", "256"],
                       "pinned 96-CU HHS Equality catalog"))
    for command, diagnostic in checks:
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode == 0 or output.exists() or diagnostic not in result.stderr:
            raise ValueError(f"Expected refusal {diagnostic!r} for {command}, received {result.stderr!r}")
    print(f"Rejected {len(checks)} invalid route, ABI, target and catalog requests before creating output")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("program", "catalog", "llvm-mc", "llvm-readobj", "ld-lld"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    with TemporaryDirectory(prefix="tl-gfx1250-equality-yaml-") as directory:
        work = Path(directory)
        for route in ROUTES:
            check_route(args, work, route)
        check_rejections(args, work)


if __name__ == "__main__":
    main()
