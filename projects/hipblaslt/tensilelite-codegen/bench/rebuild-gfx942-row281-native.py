# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
from hashlib import sha256
from pathlib import Path
import subprocess

import yaml

from Tensile.Common import Architectures
Architectures.SUPPORTED_ISA = [(9, 4, 2)]
import codegen_harness

pins = {
    281: ("0uR2vqwI49FG", "72a9408836a930b20194bd94e4a68cb3ae75a0e9c4ec9a2a0ba5da2fe8019861"),
    245: ("0uR2vqwLf9dZ", "b2cf727d4e718122f31e4aaeae8ff912a36d3eec399ff94c84dd4b775c24e5c0"),
    399: ("0uR2vqw9Ts68", "536e139237e813e74295148a26807c99cfbe87bcd2d1de47b81842c198b3f91e"),
}
parser = argparse.ArgumentParser(description="Rebuild a pinned gfx942 grouped HHS code object")
parser.add_argument("--row", type=int, choices=pins, default=281)
parser.add_argument("catalog", type=Path)
parser.add_argument("llvm", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
llvm = args.llvm.resolve()
raw = args.catalog.read_bytes()
if sha256(raw).hexdigest() != "d9a3406a6d48b7424b5cb53d5ee8ef75e9e9d613a48b743651720acd3e1a086c":
    raise SystemExit("Unexpected source catalog revision")
document = yaml.load(raw, Loader=yaml.CSafeLoader)
uid, expected_digest = pins[args.row]
row, = [r for r in document["Solutions"] if r["SolutionIndex"] == args.row and r["SolutionUID"] == uid]
document["Solutions"] = [row]
document["ExactLogic"], document["RangeLogic"] = [], []
args.output.mkdir()
subset = args.output / "single.yaml"
subset.write_text(yaml.dump(document, Dumper=yaml.CSafeDumper, sort_keys=False))
(name, assembly, error), = codegen_harness.emit_kernels_from_logic(
    str(subset.resolve()), canonical=False, limit=1)
if error:
    raise SystemExit(f"{name}: {error}")
(args.output / "original.s").write_bytes(assembly.encode())
subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx942",
                "-filetype=obj", "original.s", "-o", "original.o"], cwd=args.output, check=True)
subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", "original.o", "-o", "original.hsaco"],
               cwd=args.output, check=True)
image = args.output / "original.hsaco"
digest = sha256(image.read_bytes()).hexdigest()
if digest != expected_digest:
    raise SystemExit(f"Unexpected native image hash {digest}")
print(f"{digest}  {image}")
