# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare stock K0 code generation with the pass-through adapter."""

import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from test_k0_composition import metadata_contract
from test_llvm_k0_yaml_prefetch import K0_YAML, verify_gfx90a_pair
from test_llvm_ordinary_kernel import assemble


def run_checks(args, work):
    reference = assemble(args, args.reference, work / "original.o")
    expected = metadata_contract(reference)
    witness = f'wait pass-through gfx90a {expected["kernel"]["name"]} changed=1'
    request = work / "solution.yaml"
    env = dict(os.environ, PATH="")
    for mode in range(3):
        request.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
        command = ["--emit-k0-yaml", request, "--target", "gfx90a", "--output"]
        stock, adapted, repeated = (work / f"{name}-{mode}.s" for name in ("stock", "adapted", "repeat"))
        subprocess.run([args.stock, *command, stock], check=True, env=env)
        for destination in (adapted, repeated):
            result = subprocess.run([args.adapter, *command, destination], check=True, env=env,
                                    stderr=subprocess.PIPE, text=True)
            if result.stderr.splitlines() != [witness]:
                raise ValueError(f"Expected one post-allocation wait adapter invocation for PGR {mode}, "
                                 f"got {result.stderr!r}")
        verify_gfx90a_pair(args, stock, adapted, expected, 176, 12672)
        verify_gfx90a_pair(args, adapted, repeated, expected, 176, 12672)
        print(f"K0 PGR {mode}: adapter ran and preserved assembly, ELF, and the gfx90a launch ABI")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stock", "adapter", "reference", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, required=True, type=lambda path: Path(path).resolve())
    args = parser.parse_args()
    with TemporaryDirectory(prefix="tensilelite-wait-adapter-") as work:
        run_checks(args, Path(work))


if __name__ == "__main__":
    main()
