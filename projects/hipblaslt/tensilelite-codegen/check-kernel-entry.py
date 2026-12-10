# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare all owned K0 entry spans and inspect the emitted gfx950 probe."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def run(argv):
    return subprocess.run(argv, check=True, stdout=subprocess.PIPE).stdout


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for option in ("span-map", "reference", "fixture", "comparator", "output"):
        p.add_argument(f"--{option}", type=Path, required=True)
    for option in ("assembler", "readobj", "objdump"):
        p.add_argument(f"--{option}", type=Path)
    args = p.parse_args()
    tools = (args.assembler, args.readobj, args.objdump)
    if any(tools) and not all(tools):
        p.error("provide the assembler and both object inspectors together")
    subprocess.run(
        [sys.executable, Path(__file__).with_name("check-reference-spans.py"),
         "--owner", "TL-03a", "--span-map", args.span_map, "--reference", args.reference,
         "--fixture", args.fixture, "--comparator", args.comparator, "--output", args.output],
        check=True,
    )
    if not args.assembler:
        print("CPU assembly disabled by configuration; exact span comparison passed")
        return

    result = Path(tempfile.mkdtemp(prefix="object-", dir=args.output.resolve()))
    print(f"Kernel entry CPU evidence: {result}", flush=True)
    assembly, obj = result / "entry.s", result / "entry.o"
    assembly.write_bytes(run([args.fixture, "--assembly"]))
    subprocess.run(
        [args.assembler, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx950",
         "-filetype=obj", "-o", obj, assembly], check=True,
    )
    symbols = run([args.readobj, "--symbols", obj]).decode()
    (result / "entry.symbols").write_text(symbols)
    symbols = {name: int(value, 16) for name, value in
               re.findall(r"Name: (\S+) \(\d+\)\n\s+Value: (0x[\da-fA-F]+)", symbols)}
    base = symbols["kernel_entry_probe"]
    expected = {"label_Preload_Offset_Start": 0x104, "label_LoadArgsEnd": 0x74,
                "label_common_kernel_entry": 0x16C}
    for name, offset in expected.items():
        if symbols[name] - base != offset:
            raise ValueError(f"{name} must be at +{offset:#x} from kernel_entry_probe")

    disassembly = run([args.objdump, "--disassemble", obj]).decode()
    (result / "entry.disassembly").write_text(disassembly)
    expected_instructions = (
        (0x74, r"s_branch\s+label_common_kernel_entry", "BF82003D"),
        (0x100, r"s_nop\s+0", "BF800000"),
        (0x104, r"s_and_b32\s+s20, 0x3fffffff, s2", "861402FF 3FFFFFFF"),
    )
    for offset, pattern, bits in expected_instructions:
        if not re.search(rf"{pattern}\s+//\s+0*{base + offset:X}:\s+{bits}\b", disassembly):
            raise ValueError(f"wrong instruction at kernel_entry_probe+{offset:#x}")
    print("Legacy branch and preload NOP fallthrough offsets passed")


if __name__ == "__main__":
    main()
