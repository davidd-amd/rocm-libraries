# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the explicit gfx950 Stream-K launch profiles."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

from artifact_compare import require_equal_bytes
from test_k0_composition import metadata_contract, verify_object
from test_llvm_k0_yaml_prefetch import K0_CATALOG
from test_llvm_ordinary_kernel import assemble, kernel_descriptor


# Linked writer capture of gfx950 HSS Origami solutions 31, 111 and 162 at 507324fffa5.
EXPECTED_ARGUMENTS = (
    ("Gemm info", 0, "u32"), ("kernel info0", 4, "u32"),
    ("kernel info1", 8, "u32"), ("numWG", 12, "u32"),
    ("SizesFree0", 16, "u32"), ("SizesFree1", 20, "u32"),
    ("SizesFree2", 24, "u32"), ("SizesSum0", 28, "u32"),
    ("A", 32, "f16*"), ("B", 40, "f16*"),
    ("strideA0", 48, "u32"), ("strideA1", 52, "u32"),
    ("strideB0", 56, "u32"), ("strideB1", 60, "u32"),
    ("AddressFlags", 64, "f32*"),
    ("ItersPerTile", 72, "u32"), ("MagicNumberItersPerTile", 76, "u32"),
    ("MagicShiftItersPerTile", 80, "u32"), ("SKItersPerWG", 84, "u32"),
    ("skGrid", 88, "u32"), ("skTiles", 92, "u32"),
    ("alpha", 96, "f32"), ("beta", 100, "f32"), ("AddressWS", 104, "f32*"),
    ("D", 112, "f32*"), ("C", 120, "f32*"),
    ("strideD0", 128, "u32"), ("strideD1", 132, "u32"),
    ("strideC0", 136, "u32"), ("strideC1", 140, "u32"),
    ("AddressScaleAlphaVec", 144, "f32*"), ("bias", 152, "void*"),
    ("biasType", 160, "u32"), ("StrideBias", 164, "u32"),
    ("activationAlpha", 168, "f32"), ("activationBeta", 172, "f32"),
    ("activationType", 176, "u32"), ("batchOffsetD", 180, "u64"),
    ("batchOffsetC", 188, "u64"), ("batchOffsetA", 196, "u64"),
    ("batchOffsetB", 204, "u64"),
)


def expected_argument(name, offset, encoding):
    pointer = encoding.endswith("*")
    record = {
        "name": name,
        "offset": str(offset),
        "size": "8" if pointer or encoding == "u64" else "4",
        "value_kind": "global_buffer" if pointer else "by_value",
        "value_type": encoding.removesuffix("*"),
    }
    if pointer:
        record["address_space"] = "generic"
    return record


def verify_stream_k_object(args, obj, symbol, *, relocatable, depth128, double_bank,
                           tile_rows=160, input_encoding="f16"):
    dump = subprocess.check_output(
        [args.llvm_readobj, "--file-headers", "--sections", "--symbols", "--notes",
         "--relocations", "--hex-dump=.rodata", obj], text=True)
    if relocatable:
        verify_object(dump, symbol)
    metadata = metadata_contract(dump)
    kernel = metadata["kernel"]
    if metadata["version"] != 3 or any(kernel.get(field) != value for field, value in (
        ("name", symbol), ("symbol", symbol + ".kd"), ("kernarg_segment_size", "216"),
        ("kernarg_segment_align", "8"), ("max_flat_workgroup_size", "256"), ("wavefront_size", "64"),
    )):
        raise ValueError(f"{symbol} changed its version, symbol, argument size or geometry")
    expected = [expected_argument(name, offset, f"{input_encoding}*" if name in ("A", "B") else encoding)
                for name, offset, encoding in EXPECTED_ARGUMENTS]
    if metadata["args"] != expected:
        for index, (original, candidate) in enumerate(zip(expected, metadata["args"])):
            if original != candidate:
                raise ValueError(f"{symbol} argument {index} changed from {original} to {candidate}")
        raise ValueError(f"{symbol} expected {len(expected)} argument records, got {len(metadata['args'])}")
    descriptor = kernel_descriptor(dump)
    if depth128:
        compact_lds, padded_lds = {
            32: (4100, 4484), 64: (6148, 6660), 96: (8196, 8836),
            128: (10244, 11012), 160: (12292, 13188),
        }[tile_rows]
        expected_lds = compact_lds if args.compact_lds else padded_lds
        if double_bank:
            expected_lds += 16384
        if (descriptor["lds"], descriptor["scratch"]) != (expected_lds, 0):
            raise ValueError(f"{symbol} expected {expected_lds} LDS bytes and zero scratch, "
                             f"got {descriptor['lds']} LDS bytes and {descriptor['scratch']} scratch bytes")
    for field, value in (
        ("arguments", 216), ("user_sgprs", 13), ("kernarg_pointer", 1),
        ("workgroup_x", 1), ("workgroup_y", 1), ("workgroup_z", 1),
        ("workitem_id", 0), ("wave32", 0), ("preload_length", 11), ("preload_offset", 0),
    ):
        if descriptor[field] != value:
            raise ValueError(f"{symbol} descriptor {field} expected {value}, got {descriptor[field]}")


def verify_named_profile(args, work, profile, experiment=None, *, tile_rows=160, input_encoding="f16"):
    profile_name = profile if input_encoding == "f16" else f"{profile}-{input_encoding}"
    configuration = f"k0-{tile_rows}x32-sk5-{profile_name}"
    if experiment:
        configuration += f"-{experiment}"
    symbol = f"tensilelite_stream_k5_{profile_name.replace('-', '_')}"
    if tile_rows != 160:
        symbol += f"_{tile_rows}x32"
    first, second = (work / f"{configuration}-{i}.s" for i in (0, 1))
    command = [args.program, "--emit-config", configuration, "--target", "gfx950", "--output"]
    for source in (first, second):
        subprocess.run([*command, source], check=True)
        assemble(args, source, source.with_suffix(".o"))
    require_equal_bytes(first.read_bytes(), second.read_bytes(), f"{configuration} repeat assembly")
    obj = first.with_suffix(".o")
    require_equal_bytes(obj.read_bytes(), second.with_suffix(".o").read_bytes(), f"{configuration} repeat ELF")
    depth128 = profile.endswith("-depth128")
    double_bank = experiment in ("prefetch2", "wide128-prefetch2")
    verify_stream_k_object(args, obj, symbol, relocatable=True, depth128=depth128,
                           double_bank=double_bank, tile_rows=tile_rows, input_encoding=input_encoding)
    assembly = first.read_text()
    mfma_count = len(re.findall(rf"^\s*v_mfma_f32_16x16x32_{input_encoding} ", assembly, re.M))
    expected_counts = (5, 10) if profile in ("dynamic-pair", "split2", "mixed-split2", "split3") else (5,)
    wide = experiment in ("wide128", "wide128-prefetch2")
    if profile == "split3-depth64" or wide:
        expected_counts = (10,)
    if tile_rows != 160:
        expected_counts = (tile_rows // 32,)
    if wide and not re.search(r"^\s*global_load_(?:dwordx4|b128) ", assembly, re.M):
        raise ValueError(f"{configuration} omitted the 128-bit operand loads")
    if mfma_count not in expected_counts:
        raise ValueError(f"{configuration} emitted {mfma_count} MFMA32 operations, expected {expected_counts}")
    if depth128 or profile in ("tree-pair", "dynamic-pair", "split2", "mixed-split2", "split3", "split3-depth64"):
        for instruction in ("buffer_wbl2 sc1", "buffer_inv sc1", "s_barrier"):
            if instruction not in assembly:
                raise ValueError(f"{configuration} omitted {instruction} from the peer flag protocol")
    if depth128 or profile in ("dynamic", "dynamic-pair", "split2", "mixed-split2", "split3", "split3-depth64"):
        atomic_count = 1 if profile == "dynamic" else 2
        if len(re.findall(r"^\s*(?:s|global|flat)_atomic_inc(?:_u32)? ", assembly, re.M)) != atomic_count:
            raise ValueError(f"{configuration} did not emit {atomic_count} wrapping atomic increments")
        if "s_barrier" not in assembly:
            raise ValueError(f"{configuration} omitted the mailbox workgroup barrier")
    bad = work / f"{configuration}-incorrect-output.s"
    incompatible = ["--ab-format", "bf16"] if input_encoding == "f16" else ["--operand-layout", "b-k"]
    result = subprocess.run([*command, bad, *incompatible], capture_output=True, text=True)
    if result.returncode == 0 or bad.exists() or "Unsupported gfx950 Stream-K configuration" not in result.stderr:
        raise ValueError(f"{configuration} accepted an incompatible input option: {result.stderr}")
    if args.rocjitsu_runner:
        image = work / f"{configuration}.hsaco"
        subprocess.run([args.ld_lld, "-shared", obj, "-o", image], check=True)
        verify_stream_k_object(args, image, symbol, relocatable=False, depth128=depth128,
                               double_bank=double_bank, tile_rows=tile_rows, input_encoding=input_encoding)
        runner = [args.rocjitsu_runner, args.rocjitsu_config, image, symbol]
        env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
        geometry = [] if tile_rows == 160 else [str(tile_rows)]
        subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}", *geometry], check=True, env=env)
        if depth128 or profile in ("dynamic", "split2", "mixed-split2"):
            subprocess.run([*runner, "--gfx950-stream-k-epilogue", profile_name, *geometry], check=True, env=env)
        if depth128 or profile in ("persistent", "tree-pair", "dynamic", "dynamic-pair", "split2", "mixed-split2", "split3", "split3-depth64"):
            subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}-rejections", *geometry], check=True, env=env)
        if tile_rows in (64, 128):
            subprocess.run([*runner, "--gfx950-stream-k-split4-depth128-workspace-markers", *geometry],
                           check=True, env=env)


def verify_catalog_guard(args, work):
    catalog = work / "stream-k-catalog.yaml"
    catalog.write_text(K0_CATALOG.replace("DefaultSolution:", "DefaultSolution:\n  StreamK: 5"))
    inspection = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog], text=True))
    solutions = inspection["solutions"]
    if not solutions or any(entry["status"] != "rejected" or "require StreamK: 0" not in entry["reason"]
                            for entry in solutions):
        raise ValueError("The ordinary catalog reader accepted a Stream-K=5 solution")


def verify_stream_k_catalog(args, work):
    catalog = Path(__file__).parent / "tests" / "fixtures" / "gfx950-stream-k-origami.yaml"
    profiles = {
        2: {31: "k0-160x32-sk5-split2"},
        3: {31: "k0-160x32-sk5-split3", 111: "k0-160x32-sk5-split3-depth64"},
        4: {166: "k0-128x32-sk5-split4-depth128", 170: "k0-96x32-sk5-split4-depth128",
            175: "k0-64x32-sk5-split4-depth128", 181: "k0-32x32-sk5-split4-depth128"},
    }
    for parts, expected in profiles.items():
        schedule = ["--stream-k-parts", str(parts)]
        inspected = json.loads(subprocess.check_output(
            [args.program, "--inspect-k0-yaml", catalog, *schedule], text=True))
        accepted = {row["solution_index"]: row for row in inspected["solutions"]
                    if row["status"] == "accepted"}
        if accepted.keys() != expected.keys():
            raise ValueError(f"Stream-K with {parts} parts admitted {sorted(accepted)}, expected {sorted(expected)}")
        for index, configuration in expected.items():
            for name, value in {
                "configuration": configuration, "stream_k_parts": parts, "stream_k_schedule": "all-split",
                "launch_abi": "standalone-v3-216", "kernarg_bytes": 216, "argument_fields": 41,
            }.items():
                if accepted[index][name] != value:
                    raise ValueError(f"Stream-K row {index} reported {name}={accepted[index][name]}, expected {value}")
            workspace_width = {166: 4, 175: 2}.get(index, 1)
            if accepted[index].get("workspace_vector_width", 1) != workspace_width:
                raise ValueError(f"Stream-K row {index} did not preserve workspace packing {workspace_width}")
            output = work / f"catalog-{index}-{parts}.s"
            subprocess.run([args.program, "--emit-k0-yaml", catalog, "--output", output,
                            "--solution-index", str(index), *schedule], check=True)
            named = work / f"{configuration}-0.s"
            require_equal_bytes(named.read_bytes(), output.read_bytes(), f"Stream-K catalog row {index}, {parts} parts")

    altered = work / "origami-vector-store.yaml"
    altered.write_text(catalog.read_text().replace("StoreVectorWidth: 1", "StoreVectorWidth: 2"))
    wrong_vector = work / "origami-wrong-vector-layout.yaml"
    wrong_vector.write_text(catalog.read_text().replace("VectorWidthA: 4", "VectorWidthA: 1")
                            .replace("VectorWidthA: 2", "VectorWidthA: 1"))
    rejected = work / "rejected.s"
    for fixture, options in (
        (catalog, ["--solution-index", "31"]),
        (catalog, ["--stream-k-parts", "3"]),
        (catalog, ["--solution-index", "111", "--stream-k-parts", "2"]),
        (catalog, ["--solution-index", "31", "--stream-k-parts", "4"]),
        (catalog, ["--solution-index", "170", "--stream-k-parts", "3"]),
        (altered, ["--solution-index", "31", "--stream-k-parts", "2"]),
        (altered, ["--solution-index", "170", "--stream-k-parts", "4"]),
        (altered, ["--solution-index", "181", "--stream-k-parts", "4"]),
        (wrong_vector, ["--solution-index", "166", "--stream-k-parts", "4"]),
        (wrong_vector, ["--solution-index", "175", "--stream-k-parts", "4"]),
    ):
        result = subprocess.run([args.program, "--emit-k0-yaml", fixture, "--output", rejected, *options],
                                capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"Stream-K unexpectedly accepted {fixture.name} {options}")


def verify_bf16_catalog(args, work):
    fp16_catalog = Path(__file__).parent / "tests" / "fixtures" / "gfx950-stream-k-origami.yaml"
    defaults = fp16_catalog.read_text().split("Solutions:\n", 1)[0]
    # These defaults affect admission for both pinned original layouts.
    source = defaults.replace("  DataType: 4\n", "  DataType: 7\n") + """\
Solutions:
- SolutionIndex: 162
  SolutionUID: 0uR2gHotteih
  DepthU: 128
  StaggerUStride: 256
"""
    catalog = work / "origami-bss.yaml"
    catalog.write_text(source)
    schedule = ["--stream-k-parts", "4"]
    inspected = json.loads(subprocess.check_output(
        [args.program, "--inspect-k0-yaml", catalog, *schedule], text=True))
    row, = inspected["solutions"]
    if (row["status"], row["solution_index"], row["ab_format"], row["kernarg_bytes"]) != (
        "accepted", 162, "bf16", 216,
    ):
        raise ValueError(f"Stream-K BSS row 162 reported {row}")
    output = work / "catalog-bss-162.s"
    emit = [args.program, "--emit-k0-yaml", catalog, "--output", output, "--solution-index", "162", *schedule]
    subprocess.run(emit, check=True)
    named = work / "k0-160x32-sk5-split4-depth128-bf16-0.s"
    require_equal_bytes(named.read_bytes(), output.read_bytes(), "Stream-K BSS catalog row 162")
    output.unlink()
    catalog.write_text(source.replace("  DataType: 7\n", "  DataType: 4\n"))
    result = subprocess.run(emit, capture_output=True, text=True)
    if result.returncode == 0 or output.exists():
        raise ValueError("Stream-K BSS row accepted an incompatible FP16 source type")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compact-lds", action="store_true", help="Expect unpadded K0 LDS staging.")
    for name in ("program", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("rocjitsu-runner", "rocjitsu-config", "ld-lld"):
        parser.add_argument("--" + name, type=Path)
    args = parser.parse_args()
    replay = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if any(replay) and not all(replay):
        parser.error("rocJitsu replay requires a runner, a simulator configuration and LLD")
    with TemporaryDirectory(prefix="tl-gfx950-stream-k-") as directory:
        work = Path(directory)
        for profile in ("static", "persistent", "tree-pair", "dynamic", "dynamic-pair", "split2",
                        "mixed-split2", "split3", "split3-depth64", "split2-depth128",
                        "split3-depth128", "split4-depth128"):
            verify_named_profile(args, work, profile)
        for experiment in ("wide128", "prefetch2", "wide128-prefetch2"):
            verify_named_profile(args, work, "split4-depth128", experiment)
        for tile_rows in (128, 96, 64, 32):
            verify_named_profile(args, work, "split4-depth128", tile_rows=tile_rows)
        verify_named_profile(args, work, "split4-depth128", input_encoding="bf16")
        verify_catalog_guard(args, work)
        verify_stream_k_catalog(args, work)
        verify_bf16_catalog(args, work)


if __name__ == "__main__":
    main()
