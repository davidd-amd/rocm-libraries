# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Replay the retained TL-18 S3 ordinary 32x16 product-shaped profile."""

import argparse
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import tempfile


_support = runpy.run_path(str(Path(__file__).with_name("check-probe-repeatability.py")))
identify, run, check_run = (_support[name] for name in ("identify", "run", "check_run"))

WRITER_REVISION = "e5f73a02845b4d3458fb4cf7c590de2e0357948c"
REFERENCE_DIGESTS = {
    "32x16.yaml": "92898d7ba8d82003e424e221f2c164836ef8aa4e2aade7c680a5cc80836d1867",
    "32x16.s": "4af2638c4ba9f5f88a0661896b745d44c3f95f05447a1b5cd4360b6bfc0b5b73",
    "32x16.o": "0e1377006d8398a9a2bb98d3029c0ced7fd62765aaed9609781c644ce9c4ff5b",
}
ASSEMBLER_DIGEST = "6cdaebe34b2baa811ec098dfd566c39c088d1492ce162e68ecf76f23d8ca4771"


def verify(args, evidence, receipt):
    def checked(command):
        check_run(run(command, evidence, receipt))

    receipt["tools"] = {
        name: identify(getattr(args, name)) for name in ("generator", "comparator", "assembler")
    }
    if receipt["tools"]["assembler"]["sha256"] != ASSEMBLER_DIGEST:
        raise ValueError("Expected the AMD LLVM 22 assembler used by the retained TL-18 S3 object")

    receipt["reference"] = {}
    for name, digest in REFERENCE_DIGESTS.items():
        receipt["reference"][name] = identify(args.reference_dir / name)
        if receipt["reference"][name]["sha256"] != digest:
            raise ValueError(f"Unexpected TL-18 S3 reference digest for {name}")

    original = args.reference_dir / "32x16.s"
    source = original.read_bytes()
    symbols = re.findall(rb"^\.globl (\S+)\s*$", source, re.M)
    if len(source) != 432511 or len(symbols) != 1:
        raise ValueError("Unexpected TL-18 S3 assembly size or exported symbol count")
    symbol = symbols[0].decode("ascii")
    receipt["symbol"] = symbol

    reference, candidate = evidence / "reference", evidence / "candidate"
    reference.mkdir()
    candidate.mkdir()
    shutil.copyfile(original, reference / "kernel.s")
    checked([args.generator, "--emit-config", "k0-32x16", "--output", candidate / "kernel.s"])
    # Compare the whole assembly before assembly, so any change reports the
    # first different source byte, even if it also makes the assembler fail.
    checked([args.comparator, reference, candidate])

    shutil.copyfile(args.reference_dir / "32x16.o", reference / "kernel.o")
    checked([args.assembler, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950", "-filetype=obj",
             candidate / "kernel.s", "-o", candidate / "kernel.o"])
    checked([args.comparator, reference, candidate])
    receipt["artifacts"] = {name: identify(candidate / name) for name in ("kernel.s", "kernel.o")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("generator", "comparator", "assembler", "reference-dir", "output-dir"):
        parser.add_argument("--" + name, type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--generator-revision", required=True)
    args = parser.parse_args()
    if not re.fullmatch("[0-9a-f]{40}", args.generator_revision):
        parser.error("pass the full generator revision")

    args.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output_dir))
    os.environ["LC_ALL"] = "C"
    receipt = {"format": 1, "profile": "k0-32x16", "status": "failed", "commands": [],
               "writer_revision": WRITER_REVISION, "generator_revision": args.generator_revision}
    try:
        verify(args, evidence, receipt)
        receipt["status"] = "passed"
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(error, file=sys.stderr)
    finally:
        report = evidence / "receipt.json"
        report.write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        print(f"k0-32x16-exact-parity: {receipt['status']}. Receipt: {report}")
    return int(receipt["status"] != "passed")


if __name__ == "__main__":
    sys.exit(main())
