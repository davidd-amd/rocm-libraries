# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
import yaml

from Tensile.Common import Architectures
Architectures.SUPPORTED_ISA = [(9, 0, 10)]
import codegen_harness

catalog, llvm, output = map(Path, sys.argv[1:])
llvm = llvm.resolve()
data = catalog.read_bytes()
if sha256(data).hexdigest() != "b49221e0a3533d871d3a3ab9b564681b960ca6ebf3083c63c64a0dc72d233666":
    raise SystemExit("Unexpected source catalog revision")
document = yaml.load(data, Loader=yaml.CSafeLoader)
row, = [r for r in document["Solutions"] if r["SolutionIndex"] == 138 and r["SolutionUID"] == "0uTnqGnKS5H3"]
for key in ("ExactLogic", "RangeLogic"):
    if key in document:
        document[key] = []
document["Solutions"] = [row]
output.mkdir()
subset = output / "single.yaml"
subset.write_text(yaml.dump(document, Dumper=yaml.CSafeDumper, sort_keys=False))
name, assembly, error = next(iter(codegen_harness.emit_kernels_from_logic(str(subset.resolve()), canonical=False, limit=1)))
if error:
    raise SystemExit(f"{name}: {error}")
(output / "original.s").write_bytes(assembly.encode())
subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx90a",
                "-filetype=obj", "original.s", "-o", "original.o"], cwd=output, check=True)
subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", "original.o", "-o", "original.hsaco"],
               cwd=output, check=True)
digest = sha256((output / "original.hsaco").read_bytes()).hexdigest()
if digest != "c80d3c3f2b516ddd50b565189ebd27323c3fc32688b2944598f079403df23f08":
    raise SystemExit(f"Unexpected native image hash {digest}")
print(f"{digest}  {output / 'original.hsaco'}")
