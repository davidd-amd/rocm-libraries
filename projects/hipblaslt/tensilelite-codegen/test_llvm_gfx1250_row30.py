# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the gfx1250 row 30 compact StaticGrid launch and optional native replay."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract, verify_object
from test_llvm_ordinary_kernel import assemble, kernel_descriptor
from test_llvm_stream_k import EXPECTED_ARGUMENTS, expected_argument


CONFIGURATION = "k0-128x24-wmma32-static-row30-grid256-compact"
SYMBOL = "tensilelite_stream_k_static_wmma_whole_batched_128x24_k64"
NATIVE_SHA256 = "11e99188345565f12dffd1f85515485e9981fe8693f4fd1867da80c50889c1cc"
ABI_FIELDS = {
    "kernarg_segment_size": "216", "kernarg_segment_align": "8",
    "max_flat_workgroup_size": "128", "wavefront_size": "32",
}


def verify(args, work):
    emit = [args.program, "--emit-config", CONFIGURATION, "--target", "gfx1250", "--output"]
    for stem in ("first", "repeat"):
        source = work / f"{stem}.s"
        obj = source.with_suffix(".o")
        subprocess.run([*emit, source], check=True)
        assemble(args, source, obj, target="gfx1250")
        subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", source.with_suffix(".hsaco")],
                       check=True)
    for extension in ("s", "o", "hsaco"):
        require_equal_bytes((work / f"first.{extension}").read_bytes(),
                            (work / f"repeat.{extension}").read_bytes(), f"row30 repeat {extension}")

    dump = subprocess.check_output(
        [args.llvm_readobj, "--file-headers", "--sections", "--symbols", "--notes",
         "--relocations", "--hex-dump=.rodata", work / "first.o"], text=True)
    verify_object(dump, SYMBOL, target="gfx1250")
    metadata = metadata_contract(dump)
    expected = [expected_argument(name, offset, "f16*" if name in {"AddressFlags", "C", "D"} else kind)
                for name, offset, kind in EXPECTED_ARGUMENTS]
    if (metadata["version"] != 3 or metadata["args"] != expected
            or any(metadata["kernel"].get(field) != value for field, value in ABI_FIELDS.items())):
        raise ValueError("row30 changed the 41-field wave32 v3 launch packet")
    descriptor = kernel_descriptor(dump)
    if descriptor["wave32"] != 1 or descriptor["scratch"] != 0:
        raise ValueError("row30 must use wave32 without a private segment")
    assembly = (work / "first.s").read_text()
    if "v_wmma_f32_16x16x32_f16" not in assembly or "scope:SCOPE_DEV" in assembly:
        raise ValueError("row30 requires WMMA and has no global peer synchronization")
    for flags in (["--target", "gfx942"], ["--prefetch", "0"], ["--operand-layout", "b-k"],
                  ["--ab-format", "bf16"], ["--cd-format", "bf16"]):
        rejected = work / "rejected.s"
        result = subprocess.run([*emit, rejected, *flags], capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"row30 admitted incompatible options {flags}")
    converter = work / "converter.s"
    result = subprocess.run([args.program, "--emit-converter", CONFIGURATION, "--target", "gfx1250",
                             "--output", converter], capture_output=True, text=True)
    if result.returncode == 0 or converter.exists():
        raise ValueError("row30 whole-tile launch does not use a converter")

    if args.rocjitsu_runner:
        replay(args, work / "first.hsaco", metadata)


def replay(args, image, metadata):
    launch = [args.rocjitsu_runner, args.rocjitsu_config]
    fixture = "--gfx1250-row30-grid256-compact"
    env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
    native_launch = None
    if args.native:
        if sha256(args.native.read_bytes()).hexdigest() != NATIVE_SHA256:
            raise ValueError("row30 replay requires the pinned normalized native image")
        notes = subprocess.check_output([args.llvm_readobj, "--notes", args.native], text=True)
        native = metadata_contract(notes)
        if (native["version"] != metadata["version"] or native["args"] != metadata["args"]
                or any(native["kernel"].get(field) != value for field, value in ABI_FIELDS.items())):
            raise ValueError("row30 LLVM launch metadata differs from the pinned native image")
        native_launch = [*launch, args.native, native["kernel"]["name"], fixture]
    for prefix, flags in ((1, []), (2, []), (3, []), (255, []), (256, []), (256, ["--map-flags"])):
        case = [str(prefix), *flags]
        report = subprocess.check_output([*launch, image, SYMBOL, fixture, *case], text=True, env=env)
        if native_launch:
            reference = subprocess.check_output([*native_launch, *case], text=True, env=env)
            if reference != report:
                raise ValueError(f"row30 native replay receipt differs for {case}")
        print(report, end="")
    subprocess.run([*launch, image, SYMBOL, fixture + "-reject"], env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("program", "llvm-mc", "llvm-readobj", "ld-lld"):
        parser.add_argument("--" + option, type=Path, required=True)
    for option in ("rocjitsu-runner", "rocjitsu-config", "native"):
        parser.add_argument("--" + option, type=Path)
    args = parser.parse_args()
    if bool(args.rocjitsu_runner) != bool(args.rocjitsu_config) or (args.native and not args.rocjitsu_runner):
        parser.error("replay requires a rocJitsu runner and configuration; the native image is optional")
    with TemporaryDirectory(prefix="tl-gfx1250-row30-") as directory:
        verify(args, Path(directory))


if __name__ == "__main__":
    main()
