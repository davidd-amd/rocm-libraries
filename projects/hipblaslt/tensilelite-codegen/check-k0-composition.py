# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Run the TL-11b full K0 composition or repeatability check."""

import argparse
from hashlib import sha256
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
ARTIFACTS = ("kernel.s", "kernel.o")

METADATA = {
    "group_segment_fixed_size": "12672", "kernarg_segment_align": "8",
    "kernarg_segment_size": "176", "max_flat_workgroup_size": "256",
    "private_segment_fixed_size": "0", "sgpr_count": "76", "vgpr_count": "27", "wavefront_size": "64",
}
ARGS = """Gemm info|kernel info0|kernel info1|numWG|SizesFree0|SizesFree1|SizesFree2|SizesSum0|A:*f16|B:*f16|strideA0|strideA1|strideB0|strideB1|alpha:f32|beta:f32|D:*f32|C:*f32|strideD0|strideD1|strideC0|strideC1|AddressScaleAlphaVec:*f32|bias:*void|biasType|StrideBias|activationAlpha:f32|activationBeta:f32|activationType|batchOffsetD:u64|batchOffsetC:u64|batchOffsetA:u64|batchOffsetB:u64"""
DIRECTIVES = {"user_sgpr_kernarg_segment_ptr": 1, "user_sgpr_count": 13,
              "user_sgpr_kernarg_preload_length": 11, "user_sgpr_kernarg_preload_offset": 0,
              "accum_offset": 32, "next_free_vgpr": 36, "next_free_sgpr": 76}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def launch_args(notes):
    section = re.findall(r"^  - \.args:\n(.*?)(?=^    \.)", notes, re.M | re.S)
    require(len(section) == 1, "expected precisely one kernel argument record")
    rows = re.split(r"^      - ", section[0], flags=re.M)[1:]
    names = ARGS.split("|")
    require(len(rows) == len(names) == 33, "expected 33 K0 launch fields")
    fields = []
    offset = 0
    for spec, row in zip(names, rows):
        name, _, kind = spec.partition(":")
        pointer, kind = kind.startswith("*"), kind.lstrip("*") or "u32"
        size = 8 if pointer or kind == "u64" else 4
        expected = {"name": name, "offset": str(offset), "size": str(size), "value_type": kind,
                    "value_kind": "global_buffer" if pointer else "by_value"}
        if pointer:
            expected["address_space"] = "generic"
        actual = dict(re.findall(r"^\s*\.([a-z_]+): +([^\n]+)$", row, re.M))
        require(actual == expected, f"launch field {name}: expected {expected}, got {actual}")
        fields.append(actual)
        offset += size
    return fields


def verify_object(raw, source, symbol):
    rendered = raw.decode()
    require("EF_AMDGPU_MACH_AMDGCN_GFX950" in rendered, "unexpected object target")
    for section in (".text", ".rodata", ".note", ".rela.rodata"):
        require(re.search(rf"^    Name: {re.escape(section)} \(\d+\)$", rendered, re.M),
                f"missing object section {section}")
    for name, section in ((symbol, ".text"), (symbol + ".kd", ".rodata")):
        definition = re.search(rf"^    Name: {re.escape(name)} \(\d+\)\n.*?^    Section: {re.escape(section)} ",
                               rendered, re.M | re.S)
        require(definition and "Symbol {" not in definition[0], f"missing {name} in {section}")
    relocations = re.findall(r"^    (0x[0-9a-f]+ R_AMDGPU_.*)$", rendered, re.M)
    require(relocations == [f"0x10 R_AMDGPU_REL64 {symbol} 0x10"], "unexpected descriptor relocation")
    metadata = {**METADATA, "name": symbol, "symbol": symbol + ".kd"}
    require("NT_AMDGPU_METADATA" in rendered and re.findall(r"^    KernArgsVersion: (\d+)$", rendered, re.M) == ["3"],
            "missing AMDGPU metadata or KernArgsVersion=3")
    for field, expected in metadata.items():
        actual = re.findall(rf"^    \.{field}: +(.+)$", rendered, re.M)
        require(actual == [expected], f"metadata {field}: expected {expected}, got {actual}")
    for directive, expected in DIRECTIVES.items():
        match = re.findall(rb"^\s*\.amdhsa_" + directive.encode() + rb"\s+(\d+)\b", source, re.M)
        require(match == [str(expected).encode()], f"unexpected .amdhsa_{directive} in assembly")
    return {"target": "gfx950", "metadata": metadata, "arguments": launch_args(rendered),
            "descriptor_relocation": relocations[0]}


def verify_regions(path, source, original, span_map):
    opcodes = re.compile(rb"^[ \t]*((?:s|v|ds|buffer|global|flat|scratch)_[a-z0-9_]+)\b", re.M)
    ledger = path.read_text().splitlines()
    require(len(ledger) == len(span_map["spans"]) == 53, "missing or additional K0 regions")
    end, names, checked = 0, set(), []
    for index, (row, expected) in enumerate(zip(ledger, span_map["spans"])):
        owner, start, stop, name = row.split("\t")
        start, stop = int(start), int(stop)
        require(owner == expected["owner"] and name and name not in names, f"region order or identity at row {index + 1}: {row!r}")
        require(start == end and start < stop <= len(source), f"invalid region coverage at row {index + 1}: {row!r}")
        body = source[start:stop]
        pinned = original[expected["start_byte"]:expected["end_byte"]]
        require(body.strip(), f"empty or whitespace-only region {name}")
        require(opcodes.findall(body) == opcodes.findall(pinned),
                f"{owner} / {name} does not preserve the mapped instruction schedule")
        # Labels are required even in the few regions that contain no operations.
        labels = re.compile(rb"(?m)^(label_[\w.]+):")
        require(labels.findall(body) == labels.findall(pinned), f"{owner} / {name} has a missing or moved label")
        checked.append({"owner": owner, "begin": start, "end": stop, "name": name,
                        "mapped_region": expected["region"], "sha256": sha256(body).hexdigest()})
        end = stop
        names.add(name)
    require(end == len(source), "unowned emitted bytes after the last K0 region")
    return checked


def verify(args, evidence, receipt):
    support = runpy.run_path(str(args.repeatability_support))
    identify, run, check_run, manifest = (support[k] for k in ("identify", "run", "check_run", "artifact_manifest"))
    for arg in ("generator", "fixture", "comparator", "reference", "span_map",
                "request_yaml", "compiler", "assembler", "readobj"):
        setattr(args, arg, getattr(args, arg).resolve(strict=True))
    def invoke(argv, cwd=evidence):
        return run(argv, cwd, receipt)
    def compare(expected, actual):
        return invoke([args.comparator, expected, actual])
    def expected_files(path, *files):
        artifacts = manifest(path)
        require(artifacts.keys() == set(files) and all("sha256" in item for item in artifacts.values()),
                f"{path}: expected {sorted(files)}, got {artifacts}")
        return artifacts
    def emit(path):
        path.mkdir()
        check_run(invoke([args.generator, "--emit-k0", "kernel.s"], cwd=path))
        return expected_files(path, "kernel.s")
    def assemble(path):
        check_run(invoke([args.assembler, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                          "-filetype=obj", "kernel.s", "-o", "kernel.o"], cwd=path))
        return expected_files(path, *ARTIFACTS)

    receipt["tools"] = {name: identify(getattr(args, name)) for name in
                        ("generator", "fixture", "comparator", "compiler", "assembler", "readobj")}
    receipt["tools"]["python"] = identify(Path(sys.executable))
    receipt["tools"]["compiler"].update(id=args.compiler_id, version=args.compiler_version)
    for tool in ("assembler", "readobj"):
        version = invoke([getattr(args, tool), "--version"])
        check_run(version)
        receipt["tools"][tool]["version"] = version.stdout.decode().splitlines()[:3]
    request, reference, span_map = identify(args.request_yaml), identify(args.reference), json.loads(args.span_map.read_bytes())
    require(reference["sha256"] == span_map["sha256"] == REFERENCE_SHA and request["sha256"] == REQUEST_SHA,
            "pinned TL-02 assembly or request hash differs")
    original = args.reference.read_bytes()
    require(len(original) == span_map["bytes"] == 410345, "incorrect pinned assembly length")
    symbol, = re.findall(rb"^\.globl (\S+)\s*$", original, re.M)
    symbol = symbol.decode()
    receipt["request"] = {"id": "k0", "target": "gfx950", "solution_index": 0, "symbol": symbol, "yaml": request}
    receipt["reference"] = {**reference, "revision": REFERENCE_REV, "span_map": identify(args.span_map)}
    receipt["declared_artifacts"] = {"assembly": ["kernel.s"], "validation_object": ["kernel.o"],
                                     "existing_workspace_conversion": "supplied by the pinned product host"}
    memory = evidence / "in-memory"
    check_run(invoke([args.fixture, memory]))
    process_runs = [memory / f"in-process-{i}" for i in range(1, 4)]
    expected_files(memory, "regions.tsv", *(f"in-process-{i}/kernel.s" for i in range(1, 4)))

    if args.mode == "repeatability":
        receipt["runs"] = []
        for family, paths in (("in-process", process_runs),
                              ("fresh-process", [evidence / f"fresh-{i}" for i in range(1, 4)])):
            for path in paths:
                if family == "fresh-process":
                    emit(path)
                artifacts = assemble(path)
                receipt["runs"].append({"family": family, "path": str(path), "artifacts": artifacts})
                check_run(compare(process_runs[0], path))
        return

    candidate = evidence / "candidate"
    receipt["candidate"] = {"path": str(candidate), "artifacts": emit(candidate)}
    check_run(compare(process_runs[0], candidate))
    source = (candidate / "kernel.s").read_bytes()
    baseline = evidence / "reference"
    baseline.mkdir()
    (baseline / "kernel.s").write_bytes(original)
    diagnostic = compare(baseline, candidate)
    require(diagnostic.returncode in (0, 1) and not diagnostic.stdout, "unable to compare with pinned reference")
    difference = diagnostic.stderr.decode().strip()
    mapped = None
    if match := re.fullmatch(r'changed artifact "kernel.s" at byte (\d+): expected (\S+), actual (\S+)', difference):
        offset = int(match[1])
        mapped = next((s for s in span_map["spans"] if s["start_byte"] <= offset < s["end_byte"]), None)
    receipt["original_comparison"] = {"matched": diagnostic.returncode == 0, "first_difference": difference or None,
                                      "mapped_reference_region": mapped, "required_to_match": False}
    receipt["regions"] = verify_regions(memory / "regions.tsv", source, original, span_map)
    receipt["region_ledger"] = identify(memory / "regions.tsv")

    partial = [row for row in receipt["regions"] if row["owner"] == "TL-10"]
    desc, stores = [source[row["begin"]:row["end"]] for row in partial]
    require(b"sgprGSUSumIdx" in desc and b"sgprSrdD" in desc, "missing split workspace pitch and descriptor update")
    require(stores.count(b"buffer_store_dword ") == 8
            and stores.count(b"v_accvgpr_read_b32 ") == 8
            and b"s_cbranch_scc1 label_GSU_5" in stores and b"label_KernelEnd" in stores,
            "missing MultipleBuffer partial store or final output bypass")

    bad = evidence / "unsupported"
    bad.mkdir()
    result = invoke([args.generator, "--emit-unsupported", "unsupported.s"], cwd=bad)
    require(result.returncode > 0, "unsupported request did not return a clean error")
    expected_files(bad)
    existing = evidence / "existing"
    existing.mkdir()
    (existing / "kernel.s").write_bytes(b"preserve existing output\n")
    before = expected_files(existing, "kernel.s")
    result = invoke([args.generator, "--emit-k0", "kernel.s"], cwd=existing)
    require(result.returncode > 0 and manifest(existing) == before, "existing output was not refused and preserved")

    validation = evidence / "validation"
    validation.mkdir()
    (validation / "kernel.s").write_bytes(source)
    artifacts = assemble(validation)
    receipt["validation"] = {"path": str(validation), "object": artifacts["kernel.o"]}
    info = invoke([args.readobj, "--file-header", "--sections", "--symbols", "--relocations", "--notes",
                   "kernel.o"], cwd=validation)
    check_run(info)
    report = evidence / "kernel.readobj.txt"
    report.write_bytes(info.stdout)
    receipt["commands"][-1]["stdout"] = str(report)
    receipt["object_check"] = verify_object(info.stdout, source, symbol)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("composition", "repeatability"))
    for flag in ("generator", "fixture", "comparator", "reference", "span-map", "request-yaml",
                 "output-dir", "compiler", "assembler", "readobj"):
        parser.add_argument(f"--{flag}", type=Path, required=True)
    parser.add_argument("--compiler-id", required=True)
    parser.add_argument("--compiler-version", required=True)
    parser.add_argument("--generator-revision")
    parser.add_argument("--fixture-smoke", action="store_true", help="record this check as fixture smoke only")
    parser.add_argument("--repeatability-support", type=Path,
                        default=Path(__file__).with_name("check-probe-repeatability.py"))
    args = parser.parse_args()
    if args.generator_revision and not re.fullmatch(r"[0-9a-f]{40}", args.generator_revision):
        parser.error("--generator-revision must name a verified 40-character revision")
    args.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output_dir.resolve()))
    os.environ["LC_ALL"] = "C"
    receipt = {"format": 1, "check": "k0-" + args.mode, "status": "failed", "commands": [],
               "generator_revision": args.generator_revision, "fixture_smoke": args.fixture_smoke,
               "environment": {"LC_ALL": "C"}}
    try:
        verify(args, evidence, receipt)
        receipt["status"] = "passed"
        print(f"{receipt['check']} {'fixture smoke ' if args.fixture_smoke else ''}passed. Receipt: {evidence / 'receipt.json'}")
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(f"{error}\nPreserved evidence: {evidence}", file=sys.stderr)
    finally:
        (evidence / "receipt.json").write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return 0 if receipt["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
