# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare one fresh TL-11b K0 emission with the approved full TL-02 reference."""

import argparse
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import tempfile


REFERENCE_REV = "72b46468583fbf282b8b207e756133547aefc3ad"
REFERENCE_SHA = "183261189721b564bd4c6d655f4b7a818454968b056211125d8583d76da6a4ea"
REQUEST_SHA = "91d05bb16d513e111e75fbca810ed7ea6f17a4a6a490be6d419e793425a0fa4d"
REFERENCE_BYTES = 410345
ARTIFACT = "kernel.s"
REQUIRED_CTEST = ("k0-span-map", "k0-composition", "k0-repeatability", "k0-exact-parity")
CHANGED = re.compile(r'changed artifact "([^"]+)" at byte (\d+): expected (0x[0-9a-f]{2}|EOF), actual (0x[0-9a-f]{2}|EOF)')
FILESET = re.compile(r'(missing|added) artifact "(.*)"', re.S)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def ownership(offset, span_map):
    for s in span_map["spans"]:
        if s["start_byte"] <= offset < s["end_byte"]:
            return {key: s[key] for key in ("owner", "region", "first_line", "last_line", "start_byte", "end_byte")}
    require(offset == span_map["bytes"], f"byte offset {offset} outside reference and EOF")
    return {"owner": None, "adjacent_owner": span_map["spans"][-1]["owner"],
            "region": "after the final owned byte"}


def decode_difference(result, span_map=None):
    if result.returncode == 0 and not result.stdout and not result.stderr:
        return {"kind": "match"}
    diagnostic = result.stderr.decode(errors="replace").removesuffix("\n")
    if result.returncode != 1 or result.stdout:
        return {"kind": "comparator_error", "diagnostic": diagnostic}
    if match := CHANGED.fullmatch(diagnostic):
        name, offset, expected, actual = match.groups()
        offset = int(offset)
        diff = {"kind": "changed", "path": name, "offset": offset, "expected": expected, "actual": actual}
        if span_map and name == ARTIFACT:
            diff["ownership"] = ownership(offset, span_map)
        return diff
    if match := FILESET.fullmatch(diagnostic):
        kind, name = match.groups()
        return {"kind": kind, "path": name}
    return {"kind": "comparator_error", "diagnostic": diagnostic}


def changed(name, offset, expected, actual):
    byte = lambda n: "EOF" if n is None else f"0x{n:02x}"
    return {"kind": "changed", "path": name, "offset": offset,
            "expected": byte(expected), "actual": byte(actual)}


def mutation_cases(output, compare, reference, name, content, offset, replacement, span_map=None):
    variants = [
        ("change", content[:offset] + bytes([replacement]) + content[offset+1:],
         changed(name, offset, content[offset], replacement)),
        ("truncate", content[:-1], changed(name, len(content)-1, content[-1], None)),
        ("append", content + b"\n", changed(name, len(content), None, 10)),
    ]
    for mode, data, expected in variants:
        candidate = output / mode
        candidate.mkdir()
        (candidate / name).write_bytes(data)
        yield mode, candidate, compare(reference, candidate, span_map), expected


def verify(args, evidence, receipt):
    support = runpy.run_path(str(args.repeatability_support))
    identify, run, check_run, manifest = (support[k] for k in ("identify", "run", "check_run", "artifact_manifest"))
    for attr in ("generator", "comparator", "span_map", "request_yaml", "compiler", "assembler", "readobj"):
        setattr(args, attr, getattr(args, attr).resolve(strict=True))
    def command(argv, cwd=evidence):
        return run(argv, cwd, receipt)

    receipt["generator_revision"] = args.generator_revision
    receipt["tools"] = {name: identify(getattr(args, name)) for name in
                        ("generator", "comparator", "compiler", "assembler", "readobj")}
    receipt["tools"]["python"] = identify(Path(sys.executable))
    receipt["tools"]["compiler"].update(id=args.compiler_id, version=args.compiler_version)
    for tool in ("assembler", "readobj"):
        result = command([getattr(args, tool), "--version"])
        check_run(result)
        receipt["tools"][tool]["version"] = result.stdout.decode().splitlines()[0:3]

    span_map = json.loads(args.span_map.read_bytes())
    ref_path = (args.reference or args.span_map.parent / span_map["reference"]).resolve(strict=True)
    require(span_map["sha256"] == REFERENCE_SHA and span_map["bytes"] == REFERENCE_BYTES,
            "span map does not describe the approved TL-02 reference")
    pinned, request = identify(ref_path), identify(args.request_yaml)
    require(pinned["sha256"] == REFERENCE_SHA and ref_path.stat().st_size == REFERENCE_BYTES,
            "reference is not the approved TL-02 assembly")
    require(request["sha256"] == REQUEST_SHA, "K0 request YAML checksum mismatch")
    original = ref_path.read_bytes()
    symbol, = re.findall(rb"^\.globl (\S+)\s*$", original, re.M)
    receipt["request"] = {"id": "k0", "target": "gfx950", "solution_index": 0,
                          "kernel_symbol": symbol.decode(), "yaml": request}
    receipt["reference"] = {**pinned, "revision": REFERENCE_REV, "span_map": identify(args.span_map)}
    receipt["declared_assembly"] = [ARTIFACT]
    receipt["declared_validation"] = ["kernel.o"]
    receipt["companion"] = "The existing TL-10 conversion helper stays with the product host; this CLI produces no helper."

    reference, candidate = evidence / "reference", evidence / "candidate"
    reference.mkdir()
    candidate.mkdir()
    (reference / ARTIFACT).write_bytes(original)
    def compare(left, right, ownership_map=None):
        return decode_difference(command([args.comparator, left, right]), ownership_map)

    try:
        check_run(command([args.generator, "--emit-k0", ARTIFACT], cwd=candidate))
    finally:
        receipt["reference_manifest"] = manifest(reference)
        receipt["candidate_manifest"] = manifest(candidate)
        receipt["candidate_path"] = str(candidate)

    diff = compare(reference, candidate, span_map)
    receipt["comparison"] = diff
    require(diff["kind"] == "match", f"K0 assembly comparison failed: {json.dumps(diff)}")
    require(list(receipt["candidate_manifest"]) == [ARTIFACT], "unexpected generated artifact inventory")
    require(receipt["reference_manifest"] == receipt["candidate_manifest"], "artifact hash inventory differs")

    validation = evidence / "validation"
    validation.mkdir()
    check_run(command([args.assembler, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                       "-filetype=obj", candidate / ARTIFACT, "-o", "kernel.o"], cwd=validation))
    receipt["validation_manifest"] = manifest(validation)
    require(list(receipt["validation_manifest"]) == ["kernel.o"], "unexpected validation artifact inventory")
    info = command([args.readobj, "--file-header", "--symbols", "--relocations", "kernel.o"], cwd=validation)
    check_run(info)
    object_report = evidence / "kernel.readobj.txt"
    object_report.write_bytes(info.stdout)
    receipt["commands"][-1]["stdout"] = str(object_report)
    relocation_report, _, symbols = info.stdout.partition(b"Symbols [\n")
    relocations = re.findall(rb"^    (0x[0-9A-Fa-f]+ R_AMDGPU_.*)$", relocation_report, re.M)
    expected_relocation = b"0x10 R_AMDGPU_REL64 " + symbol + b" 0x10"
    definition = re.search(rb"^    Name: " + re.escape(symbol) + rb" \(\d+\)\n([^}]+)", symbols, re.M)
    require(b"EF_AMDGPU_MACH_AMDGCN_GFX950" in info.stdout and b".rela.rodata {" in relocation_report
            and relocations == [expected_relocation]
            and definition and b"Section: .text " in definition.group(1),
            "unexpected gfx950 object target, descriptor relocation or entry definition")
    receipt["object_check"] = {"target": "gfx950", "entry_section": ".text",
                              "relocation": expected_relocation.decode(), "report": str(object_report)}

    mock = evidence / "mock-reference"
    mock.mkdir()
    (mock / "mock.s").write_bytes(b"abc")
    require(compare(mock, mock)["kind"] == "match", "mock equality failed")
    receipt["mutations"] = []
    for group, base, filename, data, offset, replacement, owner_map in (
        ("mock", mock, "mock.s", b"abc", 1, ord("x"), None),
        ("real", reference, ARTIFACT, (candidate / ARTIFACT).read_bytes(), 215043, ord("#"), span_map)
    ):
        output = evidence / f"{group}-mutations"
        output.mkdir()
        for mode, mutated, actual, expected in mutation_cases(output, compare, base, filename, data, offset, replacement, owner_map):
            if owner_map:
                owners = {"change": "TL-07b", "truncate": "TL-14d", "append": None}
                require(actual.get("ownership", {}).get("owner", "") == owners[mode], f"wrong owner: {actual}")
                if mode == "append":
                    require(actual["ownership"].get("adjacent_owner") == "TL-14d", "wrong append adjacency")
            receipt["mutations"].append({"case": f"{group}-{mode}", "path": str(mutated),
                                         "manifest": manifest(mutated), "diagnostic": actual})
            require({k: actual.get(k) for k in expected} == expected,
                    f"{group}-{mode}: expected {expected}, got {actual}")

    missing = evidence / "missing"
    missing.mkdir()
    added = evidence / "added"
    added.mkdir()
    (added / ARTIFACT).write_bytes(original)
    (added / "unapproved.s").touch()
    receipt["inventory_checks"] = {"missing": compare(reference, missing), "added": compare(reference, added)}
    require(receipt["inventory_checks"] == {"missing": {"kind": "missing", "path": ARTIFACT},
                                               "added": {"kind": "added", "path": "unapproved.s"}},
            "comparator accepted an invalid artifact set")
    require(identify(ref_path) == pinned and manifest(candidate) == receipt["candidate_manifest"],
            "the original or accepted candidate changed during mutations")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("generator", "comparator", "output-dir", "span-map", "request-yaml", "compiler", "assembler", "readobj"):
        parser.add_argument(f"--{flag}", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--repeatability-support", type=Path,
                        default=Path(__file__).with_name("check-probe-repeatability.py"))
    parser.add_argument("--compiler-id", required=True)
    parser.add_argument("--compiler-version", required=True)
    parser.add_argument("--generator-revision", required=True)
    parser.add_argument("--fixture-smoke", action="store_true",
                        help="mark a comparator test that uses a fixture, with no generator acceptance")
    args = parser.parse_args()
    if not args.fixture_smoke and not re.fullmatch("[0-9a-f]{40}", args.generator_revision):
        parser.error("pass the exact 40-character product revision as --generator-revision")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output_dir.resolve()))
    os.environ["LC_ALL"] = "C"
    receipt = {"format": 1, "check": "k0-exact-parity", "status": "failed", "fixture_smoke": args.fixture_smoke,
               "required_ctest": list(REQUIRED_CTEST), "commands": [], "environment": {"LC_ALL": "C"}}
    try:
        verify(args, evidence, receipt)
        receipt["status"] = "passed"
        print(f"K0 exact parity {'fixture smoke ' if args.fixture_smoke else ''}passed. Receipt: {evidence / 'receipt.json'}")
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(f"{error}\nPreserved evidence: {evidence}", file=sys.stderr)
    finally:
        (evidence / "receipt.json").write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return 0 if receipt["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
