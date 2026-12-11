# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--program", required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--owner", required=True)
    parser.add_argument("--llvm-mc")
    parser.add_argument("--llvm-readobj")
    parser.add_argument("--alternate-label")
    parser.add_argument("--alternate-offset", type=lambda value: int(value, 0))
    args = parser.parse_args()

    reference = args.reference.read_bytes()
    lines = reference.splitlines(keepends=True)
    symbol = next(line.split()[1].decode() for line in lines if line.startswith(b".globl "))
    intervals = [span for span in json.loads(args.map.read_text())["spans"]
                 if span["owner"] == args.owner]
    generated = subprocess.check_output([args.program, symbol]).split(b"\0")
    if len(generated) != len(intervals):
        raise SystemExit(f"{args.owner} generated {len(generated)} intervals, expected {len(intervals)}")
    for span, actual in zip(intervals, generated):
        start, end = span["first_line"], span["last_line"]
        expected = reference[span["start_byte"]:span["end_byte"]]
        if actual != expected:
            mismatch = next((i for i, pair in enumerate(zip(actual, expected)) if pair[0] != pair[1]),
                            min(len(actual), len(expected)))
            raise SystemExit(f"{args.owner} lines {start}-{end}, mismatch at byte {mismatch}:"
                             f"\nexpected {expected[mismatch:mismatch+68]!r}"
                             f"\nactual   {actual[mismatch:mismatch+68]!r}")

    if args.alternate_label:
        check_preload_assembly(args, symbol)


def check_preload_assembly(args, symbol):
    # The original K0 alternate entry falls through one nop before the preload label.
    with tempfile.TemporaryDirectory(prefix="tensilelite-entry-") as out:
        object_file = Path(out) / "entry.o"
        assembly = subprocess.check_output([args.program, symbol, "--assemble"])
        subprocess.run([args.llvm_mc, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
                        "-filetype=obj", "-o", str(object_file)],
                       input=assembly, check=True)
        symbols = subprocess.check_output([args.llvm_readobj, "--symbols", object_file], text=True)
        values = {name: int(value, 16) for name, value in
                  re.findall(r"Name: (\S+) \(\d+\)\n\s+Value: (0x[0-9a-fA-F]+)", symbols)}
        offset = values[args.alternate_label] - values[symbol]
        if offset != args.alternate_offset + 4:
            raise SystemExit(f"{args.alternate_label} at {offset:#x}, expected {args.alternate_offset + 4:#x}")
        dump = subprocess.check_output([args.llvm_readobj, "--hex-dump=.text", object_file], text=True)
        words = {}
        for row in dump.splitlines():
            if row.startswith("0x"):
                address, *contents = row.split()
                for index, word in enumerate(contents[:4]):
                    if re.fullmatch("[0-9a-f]{8}", word):
                        words[int(address, 16) + index * 4] = word
        if words[values[symbol] + args.alternate_offset] != "000080bf":
            raise SystemExit("the pinned preload entry does not fall through one s_nop 0")



if __name__ == "__main__":
    main()
