# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the exact grouped K1 capture and interleaved K0/K1 generation."""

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
identify = _support["identify"]
run = _support["run"]
check_run = _support["check_run"]
manifest = _support["artifact_manifest"]

K0_ASSEMBLY = "183261189721b564bd4c6d655f4b7a818454968b056211125d8583d76da6a4ea"
K1_ASSEMBLY = "afc353a0552a6ad28d1e134c765f3773d9d513423ab5a17d0bbcf3b53d10e790"
K1_REQUEST = "acf44b3713f4fc77c6fec7fd7250ab87035884522abd0a4b1f0fc0fcfbab7cf7"
WRITER = "72b46468583fbf282b8b207e756133547aefc3ad"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def validate_input(args, evidence, receipt):
    capture = json.loads((args.k1_reference_dir / "capture.json").read_bytes())
    require((capture["source_revision"], capture["solution_index"], capture["logic_sha256"],
             capture["assembly_sha256"], capture["assembly_bytes"]) ==
            (WRITER, 0, K1_REQUEST, K1_ASSEMBLY, 536790), "Unexpected K1 capture identity")
    yaml = args.k1_reference_dir / "solution.yaml"
    original = args.k1_reference_dir / "kernel.s"
    require(identify(yaml)["sha256"] == K1_REQUEST, "K1 request YAML checksum mismatch")
    require(identify(original)["sha256"] == K1_ASSEMBLY and original.stat().st_size == 536790,
            "K1 assembly fixture checksum or size mismatch")
    require(identify(args.k0_reference)["sha256"] == K0_ASSEMBLY, "K0 assembly fixture checksum mismatch")
    expected = {}
    for name, path in (("k0", args.k0_reference), ("k1", original)):
        dest = evidence / "reference" / name
        dest.mkdir(parents=True)
        shutil.copyfile(path, dest / "kernel.s")
        expected[name] = dest
    receipt["references"] = {"k0": identify(args.k0_reference), "k1": identify(original),
                             "k1_request": identify(yaml), "k1_writer_revision": WRITER, "solution_index": 0}
    return expected


def compare_and_assemble(candidate, reference, args, evidence, receipt):
    def checked(argv, cwd):
        result = run(argv, cwd, receipt)
        check_run(result)
        return result

    # The existing comparator checks the file inventory and reports the first
    # byte and the expected/actual values if the assembly differs.
    checked([args.comparator, reference, candidate], evidence)
    require(manifest(candidate) == manifest(reference), f"{candidate}: mismatched artifact inventory")
    obj = candidate.parent / (candidate.name + ".o")
    checked([args.assembler, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950", "-filetype=obj",
             candidate / "kernel.s", "-o", obj], evidence)
    return {"kernel.s": identify(candidate / "kernel.s"), "kernel.o": identify(obj)}


def verify(args, evidence, receipt):
    expected = validate_input(args, evidence, receipt)
    receipt["tools"] = {name: identify(getattr(args, name))
                        for name in ("generator", "comparator", "compiler", "assembler", "readobj")}
    receipt["tools"]["compiler"].update(id=args.compiler_id, version=args.compiler_version)
    if args.mode == "parity":
        candidate = evidence / "k1"
        candidate.mkdir()
        check_run(run([args.generator, "--emit-config", "k1", "--output", "kernel.s"], candidate, receipt))
        receipt["artifacts"] = compare_and_assemble(candidate, expected["k1"], args, evidence, receipt)
        symbol, = re.findall(rb"^\.globl (\S+)\s*$", (candidate / "kernel.s").read_bytes(), re.M)
        report = run([args.readobj, "--file-header", "--symbols", "--relocations", evidence / "k1.o"],
                     evidence, receipt, "k1.readobj")
        check_run(report)
        relocs, _, symbols = report.stdout.partition(b"Symbols [\n")
        reloc = b"0x10 R_AMDGPU_REL64 " + symbol + b" 0x10"
        entry = re.search(rb"^    Name: " + re.escape(symbol) + rb" \(\d+\)\n([^}]+)", symbols, re.M)
        require(b"EF_AMDGPU_MACH_AMDGCN_GFX950" in report.stdout and b".rela.rodata {" in relocs
                and re.findall(rb"^    (0x[0-9A-Fa-f]+ R_AMDGPU_.*)$", relocs, re.M) == [reloc]
                and entry and b"Section: .text " in entry.group(1),
                "Unexpected K1 gfx950 descriptor relocation or kernel entry")
        receipt["k1_symbol"] = symbol.decode()
        receipt["k1_relocation"] = reloc.decode()
    else:
        receipt["tools"]["fixture"] = identify(args.fixture)
        check_run(run([args.fixture, evidence / "in-process"], evidence, receipt))
        runs = {}
        for name in ("k0", "k1"):
            runs[name] = {}
            for i in range(1, 4):
                child = evidence / f"cli-{i}" / name
                child.mkdir(parents=True)
                check_run(run([args.generator, "--emit-config", name, "--output", "kernel.s"], child, receipt))
                for label, candidate in ((f"cli-{i}", child),
                                         (f"in-process-{i}", evidence / "in-process" / f"round-{i}" / name)):
                    runs[name][label] = compare_and_assemble(candidate, expected[name], args, evidence, receipt)
            require(len({tuple(files[k]["sha256"] for k in ("kernel.s", "kernel.o"))
                         for files in runs[name].values()}) == 1,
                    f"{name} assembly or object is not repeatable")
        receipt["runs"] = runs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("parity", "repeatability"))
    for flag in ("generator", "comparator", "compiler", "assembler", "readobj",
                 "k0-reference", "k1-reference-dir", "output-dir"):
        parser.add_argument("--" + flag, type=lambda arg: Path(arg).resolve(), required=True)
    parser.add_argument("--fixture", type=lambda arg: Path(arg).resolve())
    for flag in ("generator-revision", "compiler-id", "compiler-version"):
        parser.add_argument("--" + flag, required=True)
    args = parser.parse_args()
    if not re.fullmatch("[0-9a-f]{40}", args.generator_revision):
        parser.error("pass the exact 40-character product revision")
    if args.mode == "repeatability" and not args.fixture:
        parser.error("repeatability requires the in-process fixture")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output_dir))
    os.environ["LC_ALL"] = "C"
    receipt = {"format": 1, "check": args.mode, "generator_revision": args.generator_revision,
               "status": "failed", "commands": [], "environment": {"LC_ALL": "C"}}
    try:
        verify(args, evidence, receipt)
        receipt["status"] = "passed"
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(error, file=sys.stderr)
    finally:
        report = evidence / "receipt.json"
        report.write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")
        print(f"{args.mode}: {receipt['status']}. Receipt: {report}")
    return int(receipt["status"] != "passed")


if __name__ == "__main__":
    sys.exit(main())
