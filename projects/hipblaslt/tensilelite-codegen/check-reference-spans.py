# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare a CPU fixture's assembly spans with the original kernel bytes."""

import argparse
import hashlib
import json
import pathlib
import subprocess
import tempfile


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
    args = parser.parse_args()
    if bool(args.assembler) != bool(args.assembly_request):
        parser.error("provide the assembler and the fixture's assembly request together")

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
        print(f"{number}.s: lines {span['first_line']}–{span['last_line']} ({span['region']})", flush=True)

    subprocess.run([args.fixture.resolve(), actual], cwd=run, check=True)
    subprocess.run([args.comparator.resolve(), expected, actual], cwd=run, check=True)
    print(f"{len(owned)} exact {args.owner} reference spans passed")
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
        subprocess.run([args.assembler.resolve(), "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", "-o", run / "probe.o", assembly], cwd=run, check=True)


if __name__ == "__main__":
    main()
