# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the CPU probe fixtures and generated artifact bytes."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess


def verify_hashes(directory, expected_hashes):
    for name, expected in expected_hashes.items():
        path = directory / name
        actual = sha256(path.read_bytes()).hexdigest()
        if actual != expected:
            raise ValueError(f"{path}: expected {expected}, got {actual}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=("gcc", "clang"))
    parser.add_argument("probe_dir", type=Path)
    args = parser.parse_args()

    project = Path(__file__).resolve().parents[1]
    fixtures = Path(__file__).resolve().parent / "fixtures"
    try:
        checkpoint = json.loads((fixtures / "checkpoint.json").read_text())
        artifacts = checkpoint["probe_artifact_sha256"][args.profile]
        if len(artifacts) != 18:
            raise ValueError("expected hashes for 18 generated assembly and object files")
        verify_hashes(fixtures, checkpoint["fixture_sha256"])
        verify_hashes(args.probe_dir, artifacts)
        print(f"Verified {len(checkpoint['fixture_sha256'])} fixtures and {len(artifacts)} probe artifacts.")
        command = ["git", "-C", str(project)]
        revision = subprocess.check_output([*command, "rev-parse", "HEAD"], text=True).strip()
        changes = subprocess.check_output(
            [*command, "status", "--porcelain", "--untracked-files=all", "--", "."], text=True
        )
        if changes:
            print("Commit sibling project changes to record acceptance for a revision.")
        else:
            print(f"TL_PRODUCT_CHECK TL-20 profile={args.profile} revision={revision}")
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"codegen-sibling-checkpoint: {error}\n")


if __name__ == "__main__":
    main()
