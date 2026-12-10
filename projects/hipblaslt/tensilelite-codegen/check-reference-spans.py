# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare a CPU fixture's assembly spans with the original kernel bytes."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import tempfile


def inspect_launch(readobj, obj, symbol, kernarg_bytes, argument_count):
    report = subprocess.check_output([readobj.resolve(), "--file-header", "--notes", "--symbols", obj])
    obj.with_suffix(".readobj.txt").write_bytes(report)
    rendered = report.decode()
    if "EF_AMDGPU_MACH_AMDGCN_GFX950" not in rendered:
        raise ValueError("probe object is not gfx950")
    if not re.search(rf"^\s*Name: {re.escape(symbol)}\.kd \(\d+\)$", rendered, re.M):
        raise ValueError(f"missing object symbol for {symbol}.kd")
    if not re.search(rf"^    \.symbol: +{re.escape(symbol)}\.kd$", rendered, re.M):
        raise ValueError(f"missing metadata symbol for {symbol}.kd")
    sizes = re.findall(r"^    \.kernarg_segment_size: +(\d+)$", rendered, re.M)
    if sizes != [str(kernarg_bytes)]:
        raise ValueError(f"expected one {kernarg_bytes}-byte launch segment, found {sizes}")
    args = re.search(r"^(?:    |  - )\.args:\n(.*?)(?=^    \.)", rendered, re.M | re.S)
    fields = re.findall(r"^      - \.[a-z_]+:", args[1], re.M) if args else []
    if len(fields) != argument_count:
        raise ValueError(f"expected {argument_count} launch arguments, found {len(fields)}")
    print(f"{symbol}: gfx950 descriptor and {argument_count} fields in {kernarg_bytes}-byte launch segment")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--owner", required=True)
    parser.add_argument("--span-map", type=pathlib.Path, required=True)
    parser.add_argument("--reference", type=pathlib.Path, required=True)
    parser.add_argument("--fixture", type=pathlib.Path, required=True)
    parser.add_argument("--comparator", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--assembler", type=pathlib.Path)
    parser.add_argument("--assembly-request")
    parser.add_argument("--readobj", type=pathlib.Path)
    parser.add_argument("--launch-symbol")
    parser.add_argument("--kernarg-bytes", type=int)
    parser.add_argument("--launch-fields", type=int)
    parser.add_argument("--composition-request")
    parser.add_argument("--composition-window", nargs=3, action="append", default=[],
                        metavar=("FILE", "FIRST_LINE", "LAST_LINE"))
    args = parser.parse_args()
    if bool(args.assembler) != bool(args.assembly_request):
        parser.error("provide the assembler and the fixture's assembly request together")
    launch = (args.readobj, args.kernarg_bytes, args.launch_fields)
    if (args.launch_symbol or any(launch)) and (not args.assembler or not all(launch)):
        parser.error("launch inspection requires an assembler, readobj, byte count and argument count")
    if bool(args.composition_request) != bool(args.composition_window):
        parser.error("provide the composition request and its reference windows together")

    args.output.mkdir(parents=True, exist_ok=True)
    run = pathlib.Path(tempfile.mkdtemp(prefix="run-", dir=args.output.resolve()))
    print(f"Reference comparison evidence: {run}", flush=True)
    reference = args.reference.read_bytes()
    span_map = json.loads(args.span_map.read_bytes())
    digest = hashlib.sha256(reference).hexdigest()
    if digest != span_map["sha256"]:
        raise ValueError(f"incorrect reference SHA-256: {digest}")
    owned = [item for item in span_map["spans"] if item["owner"] == args.owner]
    if not owned:
        raise ValueError(f"{args.owner} has no mapped spans")

    expected, actual = run / "expected", run / "actual"
    expected.mkdir()
    for number, span in enumerate(owned, 1):
        data = reference[span["start_byte"]:span["end_byte"]]
        if hashlib.sha256(data).hexdigest() != span["sha256"]:
            raise ValueError(f"incorrect mapped interval: {span['region']}")
        (expected / f"{number}.s").write_bytes(data)
        print(f"{number}.s: lines {span['first_line']}–{span['last_line']} ({span['region']}), "
              f"reference [{span['start_byte']}, {span['end_byte']}) SHA-256 {span['sha256']}", flush=True)

    subprocess.run([args.fixture.resolve(), actual], cwd=run, check=True)
    subprocess.run([args.comparator.resolve(), expected, actual], cwd=run, check=True)
    print(f"{len(owned)} exact {args.owner} reference spans passed")
    if args.composition_request:
        expected_composition, composition = run / "expected-composition", run / "composition"
        expected_composition.mkdir()
        for filename, first, last in args.composition_window:
            start, = (item["start_byte"] for item in span_map["spans"] if item["first_line"] == int(first))
            end, = (item["end_byte"] for item in span_map["spans"] if item["last_line"] == int(last))
            (expected_composition / filename).write_bytes(reference[start:end])
            print(f"{filename}: composed reference lines {first}–{last}, bytes [{start}, {end})")
        subprocess.run([args.fixture.resolve(), f"--emit-{args.composition_request}-composition", composition],
                       cwd=run, check=True)
        comparator = [args.comparator.resolve(), expected_composition]
        subprocess.run([*comparator, composition / "correct"], cwd=run, check=True)
        negative = subprocess.run([*comparator, composition / "wrong"], cwd=run, capture_output=True, text=True)
        if negative.returncode != 1 or not negative.stderr.startswith("changed artifact "):
            raise ValueError(f"reordered composition must fail with a byte difference: {negative.stderr}")
        print(f"{len(args.composition_window)} exact {args.owner} composition windows passed")
        print(f"reordered composition rejected: {negative.stderr.strip()}")
    if args.assembler:
        assembly = run / "probe.s"
        subprocess.run([args.fixture.resolve(), f"--emit-{args.assembly_request}-probe", assembly], cwd=run, check=True)
        source = assembly.read_bytes()
        end = 0
        for number in range(1, len(owned) + 1):
            span = (actual / f"{number}.s").read_bytes()
            start = source.index(span, end)
            end = start + len(span)
            print(f"{number}.s: assembled probe byte interval [{start}, {end})")
        obj = run / "probe.o"
        subprocess.run([args.assembler.resolve(), "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", "-o", obj, assembly], cwd=run, check=True)
        if args.readobj:
            symbols = re.findall(rb"^\.amdhsa_kernel (\w+)$", source, re.M)
            if len(symbols) != 1:
                raise ValueError(f"expected one assembly launch symbol, found {symbols}")
            symbol = symbols[0].decode()
            if args.launch_symbol and symbol != args.launch_symbol:
                raise ValueError(f"expected launch symbol {args.launch_symbol}, found {symbol}")
            inspect_launch(args.readobj, obj, symbol, args.kernarg_bytes, args.launch_fields)


if __name__ == "__main__":
    main()
