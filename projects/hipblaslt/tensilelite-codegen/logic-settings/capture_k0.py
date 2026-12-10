# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Capture the K0 settings from the pinned product loader, outside the new path."""

from hashlib import sha256
import json
from pathlib import Path
from subprocess import check_output
import sys

from codegen_harness import solutions_from_logic
from tensilelite import LibraryIO
from tensilelite.Common.GlobalParameters import defaultSolution

SOURCE_REVISION = "e5f73a02845b4d3458fb4cf7c590de2e0357948c"
K0_DIGEST = "227c5e1de449559157d23a57987307dd77f5711a3f21b6c16b3d48344896940e"
FIELDS = ("WorkGroup", "WavefrontSize", "GlobalSplitU")


def main(path: Path) -> None:
    source = Path(LibraryIO.__file__).parent
    revision = check_output(
        ["git", "-C", source, "rev-parse", "HEAD"], text=True
    ).strip()
    if revision != SOURCE_REVISION or check_output(
        [
            "git",
            "-C",
            source,
            "status",
            "--porcelain",
            "--untracked-files=no",
            "--",
            ".",
        ]
    ):
        raise ValueError("Expected the unchanged product loader at the pinned revision")
    digest = sha256(path.read_bytes()).hexdigest()
    if digest != K0_DIGEST:
        raise ValueError(f"Expected the pinned K0 YAML, got SHA-256 {digest}")
    (solution,) = solutions_from_logic(path)
    if solution["SolutionIndex"] != 0 or solution["SolutionUID"] != "0uTnqMhRiMlj":
        raise ValueError("Pinned loader did not select the expected K0 solution")
    print(
        json.dumps(
            {
                "source_revision": revision,
                "source_sha256": digest,
                "solution_index": solution["SolutionIndex"],
                "solution_uid": solution["SolutionUID"],
                "global_defaults": {field: defaultSolution[field] for field in FIELDS},
                "resolved": {
                    "workgroup": solution["WorkGroup"],
                    "wavefront_size": solution["WavefrontSize"],
                    "global_split_u": solution["GlobalSplitU"],
                },
                "threads": solution["NumThreads"],
            },
            indent=2,
        )
    )


if __name__ == "__main__":
    main(Path(sys.argv[1]))
