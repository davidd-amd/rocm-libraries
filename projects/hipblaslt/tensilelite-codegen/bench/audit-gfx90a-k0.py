# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Audit assembled and linked gfx90a K0 sweep artifacts, including rejected schedules."""

import argparse
import csv
from itertools import product
import json
import os
import re
from pathlib import Path
import subprocess
import tempfile

from gfx90a import SOURCE, digest, inspect_image, metadata_contract, verify_early_publish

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
        schedule_diagnostic = rejected.get(name) or active.get(name, {}).get("schedule_diagnostic", "")
        if "-early-publish" in name or "-alternating-publish" in name:
            diagnostic = ""
            try:
                verify_early_publish(assembly.read_text(), alternating="-alternating-publish" in name)
            except ValueError as error:
                diagnostic = str(error)
            if diagnostic != schedule_diagnostic:
                raise ValueError(f"{name}: publication schedule does not match the build manifest")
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
               "rejected-schedule" if schedule_diagnostic else "admitted",
               schedule_diagnostic, descriptor["lds"], descriptor["scratch"], *actual)


PUBLICATION_PROFILE = re.compile(
    r"wide-p2-lto-(on|off)(-backend-o1)?-sched-(default|max-ilp|iterative-minreg)"
    r"(?:-(early|alternating)-publish)?(-compact-lds)?"
)


def write_schedule_manifests(directory, builds, rows, reference):
    # Keep each LTO setting in its own timing session.
    directories = {build.name: build for build in builds}
    manifests = {mode: json.loads((path / "manifest.json").read_text())
                 for mode, path in directories.items()}
    modes = {f"o{opt}-lto-{lto}" for opt, lto in product((1, 2), ("on", "off"))}
    if directories.keys() != modes or len(builds) != len(modes):
        raise ValueError("Schedule comparisons require all four compiler settings")
    directory.mkdir(parents=True, exist_ok=True)
    for lto in ("off", "on"):
        profiles, pairs, across_backends = {}, [], {}
        for revision, mode, name, status, reason, lds, _, asm, obj, image in rows:
            match = PUBLICATION_PROFILE.fullmatch(name)
            if match is None or match[1] != lto:
                continue
            _, o1, scheduler, requested, compact = match.groups()
            relative = os.path.relpath(directories[mode] / f"{name}.hsaco", directory)
            existing = manifests[mode]["profiles"].get(name, {})
            placement = requested or "default"
            schedule = "observed" if status == "rejected-schedule" else "intended" if requested else "control"
            profiles[name] = dict(existing, file=relative, sha256=image, assembly_sha256=asm,
                                  object_sha256=obj, source_commit=revision, staging="wide", prefetch=2,
                                  lto=lto, backend_opt=1 if o1 else 2, scheduler=scheduler,
                                  lds_publish=placement, lds_layout="compact" if compact else "padded",
                                  lds_bytes=lds, schedule_status=schedule, schedule_diagnostic=reason)
            if requested:
                control = name.replace(f"-{requested}-publish", "")
                pairs.append({"from": control, "to": name, "label": f"{control} → {name} ({schedule})"})
                across_backends.setdefault((scheduler, requested, compact), {})[1 if o1 else 2] = name
        for arms in across_backends.values():
            first, second = arms[1], arms[2]
            if profiles[first]["schedule_status"] != profiles[second]["schedule_status"]:
                pairs.append({"from": first, "to": second, "label": f"{first} ({profiles[first]['schedule_status']}) → {second} ({profiles[second]['schedule_status']}, O2)"})
        if len(profiles) != 36 or any(p["from"] not in profiles or p["to"] not in profiles for p in pairs):
            raise ValueError(f"Incomplete LTO-{lto} schedule comparison")
        output = directory / f"schedule-lto-{lto}.json"
        output.write_text(json.dumps({"target": "gfx90a", "symbol": reference["kernel"]["name"],
                                      "baseline": f"wide-p2-lto-{lto}-sched-default",
                                      "profiles": profiles, "schedule_pairs": pairs}, indent=2) + "\n")
        print(f"{output}: {len(profiles)} timing arms, {len(pairs)} explicit comparisons")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-bin", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--schedule-manifests", type=Path, help="write timing manifests for observed and intended schedules")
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
    if args.schedule_manifests:
        write_schedule_manifests(args.schedule_manifests, args.builds, rows, reference)


if __name__ == "__main__":
    main()
