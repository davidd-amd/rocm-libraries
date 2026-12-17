# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Audit assembled and linked gfx90a K0 sweep artifacts, including rejected schedules."""

import argparse
import csv
from itertools import product
import json
from pathlib import Path
import subprocess
import tempfile

from gfx90a import SOURCE, digest, inspect_image, metadata_contract

DISPATCH = {
    "arguments": 176,
    "user_sgprs": 16,
    "workgroup_x": 1,
    "workgroup_y": 1,
    "workgroup_z": 1,
    "workitem_id": 0,
    "kernarg_pointer": 1,
    "wave32": 0,
    "preload_length": 10,
    "preload_offset": 0,
}


def expected_profiles(opt, lto):
    suffix = f"-lto-{lto}" + ("-backend-o1" if opt == 1 else "")
    names = set()
    for staging, prefetch, scheduler, layout in product(
        ("scalar", "wide", "wide-a", "wide-b"), (0, 1, 2),
        ("default", "max-ilp", "iterative-minreg"), ("", "-compact-lds")
    ):
        name = f"{staging}-p{prefetch}{suffix}-sched-{scheduler}"
        names.add(name + layout)
        if staging == "wide" and prefetch == 2:
            names.update(name + arm + layout for arm in ("-early-publish", "-alternating-publish"))
        if staging == "wide" and prefetch == 1:
            names.add(name + "-wide-k-tail" + layout)
    return names


def audit(directory, llvm, reference, scratch):
    manifest = json.loads((directory / "manifest.json").read_text())
    opt = int(directory.name[1])
    lto = directory.name.rsplit("-", 1)[1]
    active = manifest["profiles"]
    rejected = manifest.get("rejected_profiles", {})
    expected = expected_profiles(opt, lto)
    if (manifest["target"] != "gfx90a" or manifest["source_dirty"] not in (False, None)
            or active.keys() & rejected.keys() or active.keys() | rejected.keys() != expected):
        raise ValueError(f"{directory}: missing, overlapping, or incorrectly identified profiles")

    if set(manifest["requests"]) != {"0", "1", "2"}:
        raise ValueError(f"{directory}: missing a prefetch request")
    for request in manifest["requests"].values():
        if digest(directory / request["file"]) != request["sha256"]:
            raise ValueError(f"{directory}: changed prefetch request")

    for name in sorted(expected):
        image = directory / f"{name}.hsaco"
        assembly = image.with_suffix(".s")
        relocatable = image.with_suffix(".o")
        layout = "compact" if name.endswith("-compact-lds") else "padded"
        descriptor = inspect_image(llvm, image, reference, "gfx90a", lds_layout=layout)
        for field, value in DISPATCH.items():
            if descriptor[field] != value:
                raise ValueError(f"{name}: {field}={descriptor[field]}, expected {value}")
        actual = [digest(path) for path in (assembly, relocatable, image)]
        if name in active and actual != [active[name][field] for field in
                                        ("assembly_sha256", "object_sha256", "sha256")]:
            raise ValueError(f"{name}: artifact digest differs from the build manifest")
        replay_o, replay_image = scratch / "replay.o", scratch / "replay.hsaco"
        subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx90a",
                        "-filetype=obj", assembly, "-o", replay_o], check=True)
        subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", replay_o, "-o", replay_image], check=True)
        if actual[1:] != [digest(replay_o), digest(replay_image)]:
            raise ValueError(f"{name}: independent assembly or link changed bytes")
        yield (manifest["source_commit"], directory.name, name,
               "rejected-schedule" if name in rejected else "admitted",
               rejected.get(name, ""), descriptor["lds"], descriptor["scratch"], *actual)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-bin", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("builds", nargs="+", type=Path, metavar="BUILD_OUTPUT")
    args = parser.parse_args()
    reference = metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
    if (len(reference["args"]), reference["version"]) != (33, 3):
        raise ValueError("Unexpected K0 reference argument contract")
    with tempfile.TemporaryDirectory(prefix="gfx90a-k0-audit-") as temp:
        rows = [row for build in args.builds for row in audit(build, args.llvm_bin, reference, Path(temp))]
    with args.output.open("w") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("source_commit", "mode", "profile", "status", "schedule_diagnostic",
                         "lds_bytes", "scratch_bytes", "assembly_sha256", "object_sha256", "hsaco_sha256"))
        writer.writerows(rows)
    print(f"{len(rows)} gfx90a K0 profiles independently assembled, linked and ABI checked")


if __name__ == "__main__":
    main()
