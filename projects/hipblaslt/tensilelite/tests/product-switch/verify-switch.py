# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the recorded product switch and its failure gates."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
from shutil import copyfile
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--mode", choices=("all", "off", "on", "rollback_off", "rollback"), default="all")
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--comparator", type=Path, required=True)
parser.add_argument("--worker-reference", type=Path, required=True)
parser.add_argument("--receipt", type=Path, required=True)
args = parser.parse_args()


def require(ok, message):
    if not ok:
        raise ValueError(message)


expected = {
    "source": "f0d63e7a6b907304faa84ecff085deaf67e92edc878c3925abd237865e3f294d",
    "source_no_comments": "031c4dbdc68c392397c736c9ac913c6cc22866448185cfed3fa7b0699b52fec8",
    "gemm": "bcec1ddaa0316b7519494eafc15b200e818f75c3bf12bf29474cec26434202a2",
    "helper": "71c573fa767d89c7c6003bc1daa47f272527dd4c0316292722867618b60d3982",
    "shard": "0c3f33a9b11f8235efe44113be3390afd21cf9ac397fece798d43b0c58cc2325",
}


def pattern(path, expr):
    matches = list(path.glob(expr))
    require(len(matches) == 1, f"Expected one {expr} in {path}: {matches}")
    return matches[0]


comparisons = args.receipt.parent / "comparison-artifacts"
mode_inputs = {
    "off": ("off2",),
    "on": ("off2", "on2", "on-repeat", "default-comments2"),
    "rollback_off": ("off2", "rollback2"),
    "rollback": ("off2", "on2", "rollback2"),
}
specs = (
    ("off2", "OFF", False, "source"),
    ("on2", "ON", True, "source"),
    ("on-repeat", "ON", True, "source"),
    ("rollback2", "OFF", False, "source"),
    ("default-comments2", "ON", True, "source_no_comments"),
)
selected = mode_inputs.get(args.mode, {entry[0] for entry in specs})
modes = {}
for label, mode, native, comment_mode in specs:
    if label not in selected:
        continue
    root = args.root / "runs" / label
    log = (root / "build.log").read_text()
    cache = (root / "CMakeCache.txt").read_text()
    require(f"TENSILELITE_ENABLE_NEW_CODEGEN:BOOL={mode}" in cache, f"{label}: unexpected mode")
    require(f"[codegen] mode={mode}" in log, f"{label}: missing mode in actual product build")
    provider = re.findall(r"\[codegen\] provider=(\w+) name=.*", log)
    require(provider == (["native"] if native else []), f"{label}: unexpected selection {provider}")
    build = root / "Tensile/build_tmp/TENSILE/assembly"
    library = root / "Tensile/library/gfx950"
    artifacts = {
        "source": pattern(build, "*.s"),
        "gemm": pattern(build, "*.co.raw"),
        "helper": pattern(library, "Kernels.so-000-gfx950.hsaco"),
        "shard": pattern(library, "*ID75a0*.dat.zlib"),
    }
    store = comparisons / label
    store.mkdir(parents=True, exist_ok=True)
    records = {}
    for role, path in artifacts.items():
        digest = sha256(path.read_bytes()).hexdigest()
        require(digest == expected[comment_mode if role == "source" else role], f"{label} {role}: {digest}")
        (store / path.name).unlink(missing_ok=True)
        copyfile(path, store / path.name)
        records[role] = {"path": str(path), "bytes": path.stat().st_size, "sha256": digest}
    modes[label] = {"mode": mode, "reported_providers": provider, "artifacts": records}

for label in ("on2", "on-repeat", "rollback2"):
    if label in selected:
        subprocess.run([args.comparator, comparisons / "off2", comparisons / label], check=True)

reference = json.loads(args.worker_reference.read_text())[0]["result"]
worker_inputs = {
    "off": ("off",),
    "on": ("on", "near-miss", "error"),
    "rollback_off": ("off",),
    "rollback": ("off", "on"),
}
worker = {}
for label, expected_provider in (
    ("off", "incumbent"),
    ("on", "native"),
    ("near-miss", "incumbent"),
    ("error", "native"),
):
    if args.mode != "all" and label not in worker_inputs[args.mode]:
        continue
    path = args.root / "workers" / label
    status = int((path / "status").read_text())
    log = (path / "cli.log").read_text()
    providers = re.findall(r"\[codegen\] provider=(\w+) name=.*", log)
    require(providers == [expected_provider], f"{label}: unexpected selection {providers}")
    if label == "error":
        require(
            status != 0
            and "RuntimeError: TL22_INJECTED_NATIVE_FAILURE" in log
            and "INCUMBENT_MUST_NOT_RUN_FOR_ADMITTED_K0" not in log
            and not (path / "worker.json").exists(),
            "The incumbent recovered an admitted failure or the error was lost",
        )
    else:
        actual = json.loads((path / "worker.json").read_text())
        require(status == 0 and len(actual) == 15 and actual == reference, f"{label}: worker result mismatched")
    worker[label] = {"status": status, "provider": providers[0], "worker_fields": 0 if label == "error" else 15}

args.receipt.write_text(json.dumps({"mode": args.mode, "device_builds": modes, "worker_checks": worker}, indent=2) + "\n")
print(f"Product switch {args.mode}: expected providers and complete outputs matched")
