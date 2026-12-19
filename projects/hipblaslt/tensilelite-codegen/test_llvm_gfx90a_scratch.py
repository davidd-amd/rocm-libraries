# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from test_k0_composition import metadata_contract


def run(command, *, env=None, check=True):
    return subprocess.run(command, env=env, check=check, capture_output=True, text=True)


def link(args, source):
    obj = source.with_suffix(".o")
    image = source.with_suffix(".hsaco")
    run([args.llvm_mc, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx90a", "-filetype=obj",
         source, "-o", obj])
    run([args.ld_lld, "-shared", obj, "-o", image])
    return image


def emit(args, work, config, name):
    source = work / f"{name}.s"
    run([args.program, "--emit-config", config, "--target", "gfx90a", "--output", source])
    return source, link(args, source)


def replay(args, image, symbol, mode, *workload, queue):
    env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1",
               TL_ROCJITSU_GFX90A_SCRATCH_QUEUE="1" if queue else "0")
    return run([args.rocjitsu_runner, args.rocjitsu_config, image, symbol, mode, *workload],
               env=env, check=False)


def require_replay(result, *markers):
    if result.returncode or any(marker not in result.stdout for marker in markers):
        raise ValueError(f"gfx90a replay failed\n{result.stdout}\n{result.stderr}")


def verify_scratch_buffer(args, work):
    witness = work / "witness.s"
    witness.write_bytes(args.witness.read_bytes())
    image = link(args, witness)
    mode = "--gfx90a-private-buffer"
    symbol = "scratch_witness"
    legacy = replay(args, image, symbol, mode, queue=False)
    if legacy.returncode != 1 or "0 of 64 scratch round trips match" not in legacy.stderr:
        raise ValueError(f"legacy queue did not expose the missing scratch registers\n{legacy.stderr}")
    require_replay(replay(args, image, symbol, mode, queue=True), "64 of 64 scratch round trips match")

    oversized = work / "oversized.s"
    fixture = witness.read_text()
    field = ".amdhsa_private_segment_fixed_size 64"
    if fixture.count(field) != 1:
        raise ValueError("the scratch witness must declare exactly 64 bytes of private memory")
    oversized.write_text(fixture.replace(field, ".amdhsa_private_segment_fixed_size 257"))
    result = replay(args, link(args, oversized), symbol, mode, queue=True)
    if result.returncode != 1 or "at most 256 private bytes per lane" not in result.stderr:
        raise ValueError(f"scratch fixture accepted an oversized private segment\n{result.stderr}")


def verify_gemm(args, work):
    for precision, suffix in (("hss", ""), ("hhs", "-hhs")):
        mode = f"--gfx90a-mfma-32x32x8{suffix}"
        for rows in (64, 128, 256):
            spilling = rows == 256
            config = f"k0-{rows}x128-mfma-32x32x8" + ("-scratch" if spilling else "") + suffix
            name = f"{rows}x128-{precision}"
            asm, image = emit(args, work, config, name)
            notes = run([args.llvm_readobj, "--notes", image]).stdout
            observed = metadata_contract(notes)
            kernel = observed["kernel"]
            if (observed["version"] != 3 or len(observed["args"]) != 26
                    or kernel["kernarg_segment_size"] != "136"
                    or kernel["max_flat_workgroup_size"] != "256" or kernel["wavefront_size"] != "64"):
                raise ValueError(f"incorrect gfx90a replay packet for {config}")
            if not spilling and kernel["private_segment_fixed_size"] != "0":
                raise ValueError(f"non-spill control acquired private memory for {config}")
            if int(kernel["private_segment_fixed_size"]) > 256:
                raise ValueError(f"private segment does not fit the fixture for {config}")

            expected = (f"matched {rows * 128} CPU GEMM cells",
                        f"matched {2 * (rows + 8) * 131} CPU GEMM cells")
            output = replay(args, image, kernel["name"], mode, str(rows), "128", queue=True)
            require_replay(output, *expected)
            if not spilling:
                legacy = replay(args, image, kernel["name"], mode, str(rows), "128", queue=False)
                require_replay(legacy, *expected)
                if legacy.stdout != output.stdout:
                    raise ValueError(f"scratch queue changed the non-spill output for {config}")
                continue

            repeated_asm, repeated_image = emit(args, work, config, f"{name}-repeat")
            for first, second in ((asm, repeated_asm), (asm.with_suffix(".o"), repeated_asm.with_suffix(".o")),
                                  (image, repeated_image)):
                if first.read_bytes() != second.read_bytes():
                    raise ValueError(f"non-deterministic gfx90a output {second}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--program", required=True)
    parser.add_argument("--witness", required=True, type=Path)
    parser.add_argument("--llvm-mc", required=True)
    parser.add_argument("--llvm-readobj", required=True)
    parser.add_argument("--ld-lld", required=True)
    parser.add_argument("--rocjitsu-runner", required=True)
    parser.add_argument("--rocjitsu-config", required=True)
    args = parser.parse_args()
    with TemporaryDirectory(prefix="tl-gfx90a-scratch-") as directory:
        work = Path(directory)
        verify_scratch_buffer(args, work)
        verify_gemm(args, work)
    print("gfx90a scratch witness and HSS/HHS GEMM replays passed")


if __name__ == "__main__":
    main()
