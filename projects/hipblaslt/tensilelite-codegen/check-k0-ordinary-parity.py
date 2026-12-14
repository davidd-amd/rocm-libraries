# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare an ordinary K0 replay with its pinned assembly and object."""

import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import sys
import tempfile
from typing import NamedTuple


_support = runpy.run_path(str(Path(__file__).with_name("check-probe-repeatability.py")))
identify, run, check_run = (_support[name] for name in ("identify", "run", "check_run"))

ASSEMBLER_DIGEST = "6cdaebe34b2baa811ec098dfd566c39c088d1492ce162e68ecf76f23d8ca4771"


class PinnedFile(NamedTuple):
    name: str
    sha256: str


@dataclass(frozen=True)
class Profile:
    capture: str
    target: str
    writer_revision: str
    solution: PinnedFile
    assembly: PinnedFile
    object: PinnedFile
    assembly_bytes: int


PROFILES = {
    "k0-32x16": Profile(
        capture="TL-18 S3",
        target="gfx950",
        writer_revision="e5f73a02845b4d3458fb4cf7c590de2e0357948c",
        solution=PinnedFile("32x16.yaml", "92898d7ba8d82003e424e221f2c164836ef8aa4e2aade7c680a5cc80836d1867"),
        assembly=PinnedFile("32x16.s", "4af2638c4ba9f5f88a0661896b745d44c3f95f05447a1b5cd4360b6bfc0b5b73"),
        object=PinnedFile("32x16.o", "0e1377006d8398a9a2bb98d3029c0ced7fd62765aaed9609781c644ce9c4ff5b"),
        assembly_bytes=432511,
    ),
    "k0-gfx942": Profile(
        capture="gfx942 inline activation / temporal D",
        target="gfx942",
        writer_revision="dfafc585d01f998bd95aa19cb590808080314514",
        solution=PinnedFile("HSS_BH_Bias.yaml", "174d58f9faef686846312669a55474dcfc9c656a8985a82fadc658643f52eb8d"),
        assembly=PinnedFile("kernel.s", "d908c66fc6b61381cb15028d7da333c7fc2d24c04672b039e5a197e5e236405b"),
        object=PinnedFile("kernel.o", "007b71ee4ff12cdc435f148f5bc5b5335ef908f192f1e26f259d632f206e911b"),
        assembly_bytes=434914,
    ),
    "k0-gfx942-nt-d": Profile(
        capture="gfx942 inline activation / non-temporal D",
        target="gfx942",
        writer_revision="dfafc585d01f998bd95aa19cb590808080314514",
        solution=PinnedFile("HSS_BH_Bias.yaml", "89229a50c22e5aced7aa88000a8b875cfe3cfbc8430a123bffc924ca554f2496"),
        assembly=PinnedFile("kernel.s", "ca09723e26f3e26ae1feeb29dafd589ef3489c2fb560afb9e1cd0de233355b6d"),
        object=PinnedFile("kernel.o", "e580f8a6255c411d696687c34f0ce333f29ca4bf36c83d775f976ddc25996c25"),
        assembly_bytes=435298,
    ),
    "k0-gfx90a": Profile(
        capture="gfx90a inline activation / temporal D",
        target="gfx90a",
        writer_revision="dfafc585d01f998bd95aa19cb590808080314514",
        solution=PinnedFile("HSS.yaml", "ed87533b4a8f9ce3f4807fd33a0537eb980751dc3763ff5354cf67de12da4c93"),
        assembly=PinnedFile("kernel.s", "1d180480486090521c272eed87bfe37e071182b57b8431475672795d57f296e7"),
        object=PinnedFile("kernel.o", "c9b6f027a0267fe3f043c3050a41ed5827210061db195e759e491d0dbd7c2db2"),
        assembly_bytes=402851,
    ),
}


def verify(args, evidence, receipt):
    profile = PROFILES[args.profile]

    def checked(command):
        check_run(run(command, evidence, receipt))

    receipt["tools"] = {
        name: identify(getattr(args, name)) for name in ("generator", "comparator", "assembler")
    }
    if receipt["tools"]["assembler"]["sha256"] != ASSEMBLER_DIGEST:
        raise ValueError(f"Expected the AMD LLVM 22 assembler used by the retained {profile.capture} object")

    receipt["reference"] = {}
    for name, digest in (profile.solution, profile.assembly, profile.object):
        receipt["reference"][name] = identify(args.reference_dir / name)
        if receipt["reference"][name]["sha256"] != digest:
            raise ValueError(f"Unexpected {profile.capture} reference digest for {name}")

    original = args.reference_dir / profile.assembly.name
    source = original.read_bytes()
    symbols = re.findall(rb"^\.globl (\S+)\s*$", source, re.M)
    if len(source) != profile.assembly_bytes or len(symbols) != 1:
        raise ValueError(f"Unexpected {profile.capture} assembly size or exported symbol count")
    symbol = symbols[0].decode("ascii")
    receipt["symbol"] = symbol

    reference, candidate = evidence / "reference", evidence / "candidate"
    reference.mkdir()
    candidate.mkdir()
    shutil.copyfile(original, reference / "kernel.s")
    checked([args.generator, "--emit-config", args.profile, "--output", candidate / "kernel.s"])
    # Compare the whole assembly before assembly, so any change reports the
    # first different source byte, even if it also makes the assembler fail.
    checked([args.comparator, reference, candidate])

    shutil.copyfile(args.reference_dir / profile.object.name, reference / "kernel.o")
    checked([args.assembler, "-triple=amdgcn-amd-amdhsa", f"-mcpu={profile.target}", "-filetype=obj",
             candidate / "kernel.s", "-o", candidate / "kernel.o"])
    checked([args.comparator, reference, candidate])
    receipt["artifacts"] = {name: identify(candidate / name) for name in ("kernel.s", "kernel.o")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=PROFILES, default="k0-32x16")
    for name in ("generator", "comparator", "assembler", "reference-dir", "output-dir"):
        parser.add_argument("--" + name, type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("--generator-revision", required=True)
    args = parser.parse_args()
    if not re.fullmatch("[0-9a-f]{40}", args.generator_revision):
        parser.error("pass the full generator revision")

    args.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output_dir))
    os.environ["LC_ALL"] = "C"
    receipt = {"format": 1, "profile": args.profile, "status": "failed", "commands": [],
               "writer_revision": PROFILES[args.profile].writer_revision, "generator_revision": args.generator_revision}
    try:
        verify(args, evidence, receipt)
        receipt["status"] = "passed"
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(error, file=sys.stderr)
    finally:
        report = evidence / "receipt.json"
        report.write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        print(f"{args.profile}-exact-parity: {receipt['status']}. Receipt: {report}")
    return int(receipt["status"] != "passed")


if __name__ == "__main__":
    sys.exit(main())
