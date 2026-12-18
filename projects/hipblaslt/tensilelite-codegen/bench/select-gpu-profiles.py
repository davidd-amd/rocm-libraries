# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Make a portable benchmark manifest containing the exact selected GPU images."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory

from gfx90a import digest, select_profiles


def copy_checked(source, destination, expected):
    shutil.copyfile(source, destination)
    if digest(destination) != expected:
        raise ValueError(f"Checksum mismatch for {source}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--baseline", required=True)
    parser.add_argument("--profile", required=True, action="append")
    args = parser.parse_args()

    try:
        source_bytes = args.manifest.read_bytes()
        source = json.loads(source_bytes)
        profiles = select_profiles(source["profiles"], args.profile, args.baseline)
        if len(profiles) < 2:
            raise ValueError("Select at least two profiles including the timing control")
        if args.output.exists():
            raise ValueError(f"Output already exists: {args.output}")

        args.output.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=args.output.parent) as tmp:
            output = Path(tmp) / "images"
            output.mkdir()
            selected = {}
            for name, item in profiles.items():
                if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", name):
                    raise ValueError(f"Invalid profile name: {name!r}")
                image = f"{name}.hsaco"
                copy_checked(args.manifest.parent / item["file"], output / image, item["sha256"])
                selected[name] = {**item, "file": image}

            result = {**source, "baseline": args.baseline, "profiles": selected,
                      "source_manifest_sha256": sha256(source_bytes).hexdigest()}
            if source_bytes != args.manifest.read_bytes():
                raise ValueError("Source manifest changed while packaging its images")
            result.pop("rejected_profiles", None)
            if "schedule_pairs" in result:
                result["schedule_pairs"] = [pair for pair in result["schedule_pairs"]
                                            if pair["from"] in profiles and pair["to"] in profiles]
            if "requests" in result:
                requests = {}
                for key, request in result["requests"].items():
                    if key not in ("0", "1", "2"):
                        raise ValueError(f"Invalid prefetch request: {key}")
                    name = f"k0-prefetch{key}.yaml"
                    copy_checked(args.manifest.parent / request["file"], output / name, request["sha256"])
                    requests[key] = {**request, "file": name}
                result["requests"] = requests
            (output / "manifest.json").write_text(json.dumps(result, indent=2) + "\n")
            output.rename(args.output)
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"Shortlist failed. {error}\n")
    print(f"Saved {len(profiles)} checked {source['target']} images in {args.output}")


if __name__ == "__main__":
    main()
