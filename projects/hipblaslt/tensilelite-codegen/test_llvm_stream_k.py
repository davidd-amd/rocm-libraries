# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Check the explicit gfx950 and gfx1250 Stream-K launch profiles."""

import argparse
from hashlib import sha256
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


# Linked writer gfx950 HSS Origami rows 31/111/162 at 507324fffa5. HHS row 161 changes C, D and flags.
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
                           tile_rows=160, tile_columns=32, input_encoding="f16", output_encoding="f32",
                           panel_depth=32, pad_a32=False):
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
    encodings = {"A": f"{input_encoding}*", "B": f"{input_encoding}*",
                 "AddressFlags": f"{output_encoding}*", "D": f"{output_encoding}*", "C": f"{output_encoding}*"}
    expected = [expected_argument(name, offset, encodings.get(name, encoding))
                for name, offset, encoding in EXPECTED_ARGUMENTS]
    if metadata["args"] != expected:
        for index, (original, candidate) in enumerate(zip(expected, metadata["args"])):
            if original != candidate:
                raise ValueError(f"{symbol} argument {index} changed from {original} to {candidate}")
        raise ValueError(f"{symbol} expected {len(expected)} argument records, got {len(metadata['args'])}")
    descriptor = kernel_descriptor(dump)
    if depth128:
        compact_lds, padded_lds = {
            (32, 32): (4100, 4484), (64, 32): (6148, 6660), (96, 32): (8196, 8836),
            (128, 32): (10244, 11012), (160, 32): (12292, 13188), (32, 64): (6148, 6788),
        }[(tile_rows, tile_columns)]
        expected_lds = compact_lds if args.compact_lds else padded_lds
        # Only the operand panels grow. The persistent mailbox still occupies four bytes.
        expected_lds = 4 + (expected_lds - 4) * (panel_depth // 32)
        if pad_a32:
            previous_padding = 0 if args.compact_lds else 8
            expected_lds += (tile_rows * panel_depth * 2 // 128) * (32 - previous_padding)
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


def verify_named_profile(args, work, profile, experiment=None, *, tile_rows=160, tile_columns=32,
                         input_encoding="f16", output_encoding="f32", operand_layout=""):
    suffix = ""
    if output_encoding == "f16":
        suffix = "-hhs"
    elif output_encoding == "bf16":
        suffix = "-bbs"
    elif input_encoding == "bf16":
        suffix = "-bf16"
    if operand_layout:
        suffix += f"-{operand_layout}"
    profile_name = profile + suffix
    configuration = f"k0-{tile_rows}x{tile_columns}-sk5-{profile_name}"
    axes = {"": "kn", "b-k": "kk", "a-free-b-k": "mk", "a-free": "mn"}[operand_layout]
    if output_encoding == "bf16":
        configuration = f"k0-{tile_rows}x{tile_columns}-sk5-{profile}-bbs-{axes}"
    elif tile_rows == 32 and output_encoding == "f16":
        configuration = f"k0-{tile_rows}x{tile_columns}-sk5-{profile}-hhs-{axes}"
    elif tile_columns == 64:
        precision = "bss" if input_encoding == "bf16" else "hss"
        configuration = f"k0-{tile_rows}x{tile_columns}-sk5-{profile}-{precision}-{axes}"
    if experiment:
        configuration += f"-{experiment}"
    symbol = f"tensilelite_stream_k5_{profile.replace('-', '_')}"
    if (tile_rows, tile_columns) != (160, 32):
        symbol += f"_{tile_rows}x{tile_columns}"
    symbol += suffix.replace("-", "_")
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
    rotation_prefix = "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate"
    tile_local_lds_a_offsets = experiment == rotation_prefix + "-bounded-a-lds-a-offsets"
    bounded_a_address = experiment == rotation_prefix + "-bounded-a" or tile_local_lds_a_offsets
    rotate_operand_registers = experiment == rotation_prefix or bounded_a_address
    pad_a32 = rotate_operand_registers or experiment in ("wide128-panel64-fragment-phi-transpose-global-b-pad-a32",
                                                        "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr1")
    narrow_b_address = experiment == "wide128-panel64-fragment-phi-transpose-global-b" or pad_a32
    transposed = experiment == "wide128-panel64-fragment-phi-transpose" or narrow_b_address
    large_panel = experiment in ("wide128-panel64", "wide128-panel64-fragment-phi") or transposed
    panel_depth = 64 if large_panel else 32
    verify_stream_k_object(args, obj, symbol, relocatable=True, depth128=depth128,
                           double_bank=double_bank, tile_rows=tile_rows, tile_columns=tile_columns,
                           input_encoding=input_encoding,
                           output_encoding=output_encoding, panel_depth=panel_depth, pad_a32=pad_a32)
    assembly = first.read_text()
    mfma_count = len(re.findall(rf"^\s*v_mfma_f32_16x16x32_{input_encoding} ", assembly, re.M))
    expected_counts = (5, 10) if profile in ("dynamic-pair", "split2", "mixed-split2", "split3") else (5,)
    wide = large_panel or experiment in ("wide128", "wide128-prefetch2", "wide128-workspace-quad")
    if profile == "split3-depth64" or wide:
        expected_counts = (10 * (panel_depth // 32),)
    if rotate_operand_registers:
        # The two wide loop phases share the scalar fallback body.
        expected_counts = (3 * 5 * (panel_depth // 32),)
    if tile_rows != 160:
        expected_counts = (tile_rows // 32 * (tile_columns // 32) * (2 if wide else 1),)
    if wide and not re.search(r"^\s*global_load_(?:dwordx4|b128) ", assembly, re.M):
        raise ValueError(f"{configuration} omitted the 128-bit operand loads")
    scalar_base_load = r"^\s*global_load_dwordx4 v\[\d+:\d+\], v\d+, s\[\d+:\d+\]"
    scalar_base_loads = len(re.findall(scalar_base_load, assembly, re.M))
    if narrow_b_address and not scalar_base_loads:
        raise ValueError(f"{configuration} omitted the scalar-base B global loads")
    if bounded_a_address and scalar_base_loads != len(re.findall(r"^\s*global_load_dwordx4 ", assembly, re.M)):
        raise ValueError(f"{configuration} emitted a full-width vector address for A or B")
    if pad_a32 and not re.search(r"^\s*ds_read_b128 ", assembly, re.M):
        raise ValueError(f"{configuration} omitted the aligned 128-bit A LDS reads")
    if tile_local_lds_a_offsets:
        a_reads = re.findall(r"^\s*ds_read_b128 v\[\d+:\d+\], (v\d+)(?: offset:(\d+))?\s*$",
                             assembly, re.M)
        expected_offsets = (0, 64, 2560, 2624, 5120, 5184, 7680, 7744, 10240, 10304)
        if not any(all(a_reads.count((base, str(offset) if offset else "")) == 2 for offset in expected_offsets)
                   for base in {base for base, _ in a_reads}):
            raise ValueError(f"{configuration} omitted the shared A LDS base and its fragment offsets")
    if transposed and not re.search(r"^\s*ds_read_b64_tr_b16 ", assembly, re.M):
        raise ValueError(f"{configuration} omitted transposing LDS reads")
    quad_workspace = experiment in ("workspace-quad", "wide128-workspace-quad")
    if experiment == "workspace-vector" or quad_workspace:
        for operation in ("load", "store"):
            opcode = rf"^\s*(?:global|flat|buffer)_{operation}_(?:dwordx4|b128) "
            if not re.search(opcode, assembly, re.M):
                raise ValueError(f"{configuration} omitted the 128-bit workspace {operation}")
        if experiment == "workspace-vector" and "ds_bpermute_b32" not in assembly:
            raise ValueError(f"{configuration} omitted the packed workspace lane exchange")
        if quad_workspace and ("quad_perm:" not in assembly or "ds_bpermute_b32" in assembly):
            raise ValueError(f"{configuration} did not use quad-permute for the packed workspace exchanges")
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
    incompatible = (["--ab-format", "bf16"] if input_encoding == "f16"
                    else ["--operand-layout", "a-free" if operand_layout == "b-k" else "b-k"])
    result = subprocess.run([*command, bad, *incompatible], capture_output=True, text=True)
    if result.returncode == 0 or bad.exists() or "Unsupported gfx950 Stream-K configuration" not in result.stderr:
        raise ValueError(f"{configuration} accepted an incompatible input option: {result.stderr}")
    if operand_layout:
        wrong_layout = "b-k" if operand_layout == "a-free-b-k" else "a-free-b-k"
        result = subprocess.run([*command, bad, "--operand-layout", wrong_layout],
                                capture_output=True, text=True)
        if result.returncode == 0 or bad.exists() or "Unsupported gfx950 Stream-K configuration" not in result.stderr:
            raise ValueError(f"{configuration} accepted an incompatible operand layout: {result.stderr}")
    if args.rocjitsu_runner:
        image = work / f"{configuration}.hsaco"
        subprocess.run([args.ld_lld, "-shared", obj, "-o", image], check=True)
        verify_stream_k_object(args, image, symbol, relocatable=False, depth128=depth128,
                               double_bank=double_bank, tile_rows=tile_rows, tile_columns=tile_columns,
                               input_encoding=input_encoding, output_encoding=output_encoding,
                               panel_depth=panel_depth, pad_a32=pad_a32)
        runner = [args.rocjitsu_runner, args.rocjitsu_config, image, symbol]
        env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
        if experiment == "packed-workspace":
            row = "153" if axes == "mn" else "180"
            subprocess.run([*runner, "--gfx950-stream-k-device-catalog",
                            f"{row}-32x64-hhs-{axes}-packed"], check=True, env=env)
            return assembly
        if tile_columns == 64 and axes == "kn" and output_encoding in ("f16", "f32"):
            b_alignment_format = "hhs" if output_encoding == "f16" else precision
            subprocess.run([*runner, "--gfx950-stream-k-b-alignment", b_alignment_format], check=True, env=env)
        if tile_columns == 64 and axes in ("mn", "mk", "kk") and output_encoding == "f32":
            subprocess.run([*runner, "--gfx950-stream-k-b-alignment", precision, axes], check=True, env=env)
        if tile_columns == 64 and output_encoding == "f32":
            if precision == "hss" and axes == "kn":
                subprocess.run([*runner, "--gfx950-stream-k-device-catalog", "180-32x64-hss-kn"], check=True, env=env)
            else:
                replay = [*runner, "--gfx950-stream-k-32x64-layout", precision, axes]
                for check in ("parts", "markers", "epilogue", "rejections"):
                    subprocess.run([*replay, check], check=True, env=env)
            return assembly
        if output_encoding == "bf16":
            replay = [*runner, "--gfx950-stream-k-bbs-layout", axes]
            if profile == "mixed-split4-depth128":
                checks = ("mixed", "mixed-markers", "mixed-null-c", "mixed-malformed")
            else:
                checks = ("parts", "markers", "epilogue", "null-c", "mixed-reject", "negative")
            for check in checks:
                subprocess.run([*replay, check], check=True, env=env)
            if profile == "mixed-split4-depth128":
                source_row = {"kn": 181, "kk": 193, "mk": 181, "mn": 162}[axes]
                subprocess.run([*runner, "--gfx950-stream-k-device-catalog",
                                f"{source_row}-mixed-bbs-{axes}"], check=True, env=env)
            else:
                negative_zero = subprocess.run([*replay, "negative-zero-null-c"], capture_output=True,
                                               text=True, env=env)
                if negative_zero.returncode == 0 or "outside uploaded buffers at 0" not in negative_zero.stderr:
                    raise ValueError("BBS raw negative-zero beta must attempt the C read")
            return assembly
        geometry = ([f"{tile_rows}x{tile_columns}"] if tile_columns != 32 else
                    [] if tile_rows == 160 else [str(tile_rows)])
        subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}", *geometry], check=True, env=env)
        if depth128 or profile in ("dynamic", "split2", "mixed-split2"):
            subprocess.run([*runner, "--gfx950-stream-k-epilogue", profile_name, *geometry], check=True, env=env)
            if output_encoding == "f16":
                subprocess.run([*runner, "--gfx950-stream-k-epilogue", f"{profile_name}-fp16-bias", *geometry],
                               check=True, env=env)
        if depth128 or profile in ("persistent", "tree-pair", "dynamic", "dynamic-pair", "split2", "mixed-split2", "split3", "split3-depth64"):
            subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}-rejections", *geometry], check=True, env=env)
        if tile_rows in (64, 128) or (tile_rows == 32 and output_encoding == "f16"):
            subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}-workspace-markers", *geometry],
                           check=True, env=env)
        if tile_rows == 32 and output_encoding == "f16":
            subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}-null-c", *geometry], check=True, env=env)
        if experiment == "workspace-vector" or quad_workspace:
            subprocess.run([*runner, f"--gfx950-stream-k-{profile_name}-misaligned-workspace", *geometry],
                           check=True, env=env)
        device_row = {(160, "f16"): "161", (128, "f16"): "165", (64, "f16"): "174"}.get(
            (tile_rows, output_encoding))
        if input_encoding == "bf16":
            device_row = {160: "162-bss", 128: "166-bss"}.get(tile_rows)
        if operand_layout:
            device_row = {"b-k": "169", "a-free-b-k": "158"}[operand_layout]
        if device_row:
            subprocess.run([*runner, "--gfx950-stream-k-device-catalog", device_row], check=True, env=env)
    return assembly


GFX1250_STATIC_PARALLEL_TILES = {
    "parallel64": ("64x64", 4),
    "parallel96": ("96x32", 4),
    "parallel63": ("32x63", 1),
    "parallel63x33": ("63x33", 1),
}

GFX1250_STATIC_PARALLEL_TAILS = {
    "parallel-k4097": (4097, ""),
    "parallel12-k6145": (6145, "12"),
    "parallel16-k8193": (8193, "16"),
    "parallel17-k8641": (8641, "17"),
}


def verify_gfx1250_converter_metadata(metadata, symbol):
    actual_arguments = tuple((int(offset), int(size), kind) for offset, size, kind in re.findall(
        r"- \.offset: +([0-9]+)\n +\.size: +([0-9]+)\n +\.value_kind: +(\w+)", metadata))
    # Pinned gfx1250 row 246 converters share the explicit packet and hidden fields.
    expected_arguments = tuple((offset, size, "by_value") for offset, size in (
        (0, 104), (104, 4), (108, 4), (112, 8), (120, 8))) + (
        (128, 4, "hidden_block_count_x"), (132, 4, "hidden_block_count_y"), (136, 4, "hidden_block_count_z"),
        (140, 2, "hidden_group_size_x"), (142, 2, "hidden_group_size_y"), (144, 2, "hidden_group_size_z"),
        (146, 2, "hidden_remainder_x"), (148, 2, "hidden_remainder_y"), (150, 2, "hidden_remainder_z"),
        (168, 8, "hidden_global_offset_x"), (176, 8, "hidden_global_offset_y"), (184, 8, "hidden_global_offset_z"),
        (192, 2, "hidden_grid_dims"))
    if actual_arguments != expected_arguments:
        raise ValueError(f"{symbol} argument metadata changed: {actual_arguments}")
    for field, value in (("name", symbol), ("symbol", symbol + ".kd"), ("kernarg_segment_size", "384"),
                         ("kernarg_segment_align", "8"), ("max_flat_workgroup_size", "1024"),
                         ("wavefront_size", "32"), ("uniform_work_group_size", "1")):
        if not re.search(rf"^ +\.{field}: +{re.escape(value)}$", metadata, re.M):
            raise ValueError(f"{symbol} changed {field}")


def verify_gfx1250_static_parallel_converter(args, work, profile):
    target = "gfx1250"
    case = profile.removesuffix("-converter")
    tail, split_suffix = GFX1250_STATIC_PARALLEL_TAILS.get(case, (0, ""))
    post_gsu = 16 if case == "parallel16" or split_suffix in ("12", "16", "17") else 8
    multi = GFX1250_STATIC_PARALLEL_TILES.get(case)
    tile, width = multi or ("32x32", 1)
    symbol = f"Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU{post_gsu}_VW{width}"
    if tail:
        suffixes = (split_suffix, split_suffix)
    else:
        suffixes = ("12", "16") if post_gsu == 16 else ("", "")
    command = [args.program, "--emit-converter"]
    tail_suffix = f"-k{tail}" if tail else ""
    configuration = f"k0-{tile}-wmma32-static-parallel{{}}{tail_suffix}-kk"
    first, second = (work / f"converter-{i}.s" for i in range(2))
    for source, suffix in zip((first, second), suffixes):
        subprocess.run([*command, configuration.format(suffix), "--target", target, "--output", source], check=True)
        assemble(args, source, source.with_suffix(".o"), target=target)
    require_equal_bytes(first.read_bytes(), second.read_bytes(), "converter repeat assembly")
    obj = first.with_suffix(".o")
    require_equal_bytes(obj.read_bytes(), second.with_suffix(".o").read_bytes(), "converter repeat ELF")
    metadata = subprocess.check_output([args.llvm_readobj, "--notes", obj], text=True)
    verify_gfx1250_converter_metadata(metadata, symbol)
    rejected = work / "converter-rejected.s"
    for mode, processor in (("k0", target), (configuration.format(suffixes[0]), "gfx950")):
        result = subprocess.run([*command[:2], mode, "--target", processor, "--output", rejected],
                                capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"{symbol} admitted {mode} on {processor}")
    if args.rocjitsu_runner:
        image = first.with_suffix(".hsaco")
        subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
        launch = [args.rocjitsu_runner, args.rocjitsu_config, image, symbol]
        env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
        if post_gsu == 8 or split_suffix == "17":
            fixture = f"--gfx1250-row246-{profile}"
            for mode in (fixture, fixture + "-reject"):
                subprocess.run([*launch, mode], check=True, env=env)
        for suffix in dict.fromkeys(suffixes):
            main = work / f"parallel{suffix}-main.s"
            subprocess.run([args.program, "--emit-config", configuration.format(suffix),
                            "--target", target, "--output", main], check=True)
            main_object = main.with_suffix(".o")
            assemble(args, main, main_object, target=target)
            main_image = main.with_suffix(".hsaco")
            subprocess.run([args.ld_lld, "-shared", "--no-undefined", main_object, "-o", main_image], check=True)
            symbol_suffix = f"_{tile}" if multi else f"{suffix}_k{tail}" if tail else suffix
            fixture_name = case if multi or tail else f"parallel{suffix}"
            main_launch = [args.rocjitsu_runner, args.rocjitsu_config, main_image,
                           f"tensilelite_stream_k_static_wmma_parallel{symbol_suffix}_kk"]
            fixture = f"--gfx1250-row246-{fixture_name}"
            for mode in (fixture, fixture + "-zero-alpha"):
                subprocess.run([*main_launch, mode, image], check=True, env=env)


GFX1250_STATIC_ROW39 = {
    "row39-grid85-compact": "mixed_batched_kk",
    "row39-grid128-compact": "whole_batched_kk",
}


def verify_gfx1250_row39_native(args, metadata, launch, fixture, env):
    native = args.rocjitsu_native_main
    pinned_hash = "d7c25db074169aabc4b4ed34d4c0bd7ccf162c3fa5a240b766b0d215a0e275e0"
    if sha256(native.read_bytes()).hexdigest() != pinned_hash:
        raise ValueError("row39 native main must be the pinned normalized gfx1250 code object")
    notes = subprocess.check_output([args.llvm_readobj, "--notes", native], text=True)
    pinned = metadata_contract(notes)
    fields = ("kernarg_segment_size", "kernarg_segment_align", "wavefront_size", "max_flat_workgroup_size")
    if (pinned["version"] != metadata["version"] or pinned["args"] != metadata["args"] or
            any(pinned["kernel"][k] != metadata["kernel"][k] for k in fields)):
        raise ValueError("row39 argument metadata differs from the pinned native main")
    original = [*launch[:2], native, pinned["kernel"]["name"], fixture]
    native_report = subprocess.check_output(original, text=True, env=env)
    llvm_report = subprocess.check_output([*launch, fixture], text=True, env=env)
    if llvm_report != native_report:
        raise ValueError("row39 native main and LLVM replay receipts differ")
    print(llvm_report, end="")


def verify_gfx1250_static_metadata(dump, symbol):
    verify_object(dump, symbol, target="gfx1250")
    native_fp16_pointers = {"AddressFlags", "D", "C"}
    expected = [expected_argument(name, offset, "f16*" if name in native_fp16_pointers else kind)
                for name, offset, kind in EXPECTED_ARGUMENTS]
    metadata = metadata_contract(dump)
    if metadata["version"] != 3 or metadata["args"] != expected:
        raise ValueError(f"{symbol} changed the 41-field native v3 argument layout")
    kernel = metadata["kernel"]
    descriptor = kernel_descriptor(dump)
    if any(kernel.get(field) != value for field, value in (
        ("name", symbol), ("symbol", symbol + ".kd"), ("kernarg_segment_size", "216"),
        ("kernarg_segment_align", "8"), ("max_flat_workgroup_size", "128"), ("wavefront_size", "32"),
    )) or descriptor["wave32"] != 1 or descriptor["scratch"] != 0:
        raise ValueError(f"{symbol} changed the wave32 launch or descriptor")
    return metadata


def verify_gfx1250_static_partials(args, work, profile):
    target = "gfx1250"
    multi = GFX1250_STATIC_PARALLEL_TILES.get(profile.removesuffix("-kk"))
    tile = multi[0] if multi else ("32x32" if profile.endswith("-kk") else "64x32")
    configuration = f"k0-{tile}-wmma32-static-{'parallel-kk' if multi else profile}"
    symbol_suffix = f"parallel_{tile}_kk" if multi else profile.replace("-", "_")
    row39 = profile in GFX1250_STATIC_ROW39
    symbol = "tensilelite_stream_k_static_wmma_" + GFX1250_STATIC_ROW39.get(profile, symbol_suffix)
    command = [args.program, "--emit-config", configuration, "--target", target, "--output"]
    first, second = (work / f"{i}.s" for i in range(2))
    for source in (first, second):
        subprocess.run([*command, source], check=True)
        assemble(args, source, source.with_suffix(".o"), target=target)
    require_equal_bytes(first.read_bytes(), second.read_bytes(), f"{configuration} repeat assembly")
    object_file = first.with_suffix(".o")
    require_equal_bytes(object_file.read_bytes(), second.with_suffix(".o").read_bytes(),
                        f"{configuration} repeat ELF")
    dump = subprocess.check_output(
        [args.llvm_readobj, "--file-headers", "--sections", "--symbols", "--notes",
         "--relocations", "--hex-dump=.rodata", object_file], text=True)
    metadata = verify_gfx1250_static_metadata(dump, symbol)
    assembly = first.read_text()
    parallel = profile.startswith("parallel")
    needs_peer_sync = not parallel and profile not in (
        "whole-batched-kk", "grid4096-batched-kk", "row39-grid128-compact")
    instructions = ("v_wmma_f32_16x16x32_f16",)
    if not parallel:
        instructions += ("s_barrier_signal", "s_barrier_wait")
    for instruction in instructions:
        if instruction not in assembly:
            raise ValueError(f"{configuration} omitted {instruction}")
    if ("scope:SCOPE_DEV" in assembly) != needs_peer_sync:
        raise ValueError(f"{configuration} emitted the wrong peer synchronization")
    other_layout = "a-free-b-k" if profile.endswith("-kk") else "b-k"
    for flags in (["--prefetch", "0"], ["--operand-layout", other_layout],
                  ["--ab-format", "bf16"], ["--cd-format", "bf16"]):
        rejected = work / "rejected.s"
        result = subprocess.run([*command, rejected, *flags], capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"{configuration} admitted the incompatible options {flags}")
    if args.rocjitsu_runner:
        image = first.with_suffix(".hsaco")
        subprocess.run([args.ld_lld, "-shared", "--no-undefined", object_file, "-o", image], check=True)
        launch = [args.rocjitsu_runner, args.rocjitsu_config, image, symbol]
        env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
        fixture = "--gfx1250-static-row26" + ("-" + profile if profile != "pair" else "")
        modes = (fixture, fixture + "-reject")
        if row39:
            fixture = "--gfx1250-" + profile
            modes = (fixture, fixture + "-reject")
            if args.rocjitsu_native_main:
                verify_gfx1250_row39_native(args, metadata, launch, fixture, env)
                modes = (fixture + "-reject",)
        elif profile == "pair-kk":
            modes = ("--gfx1250-static-row246", "--gfx1250-static-row246-reject")
        elif profile == "cross-tile-kk":
            base = "--gfx1250-static-row246-cross-tile"
            modes = (base, base + "-edge", base + "-reject")
        elif profile == "mixed-whole-kk":
            base = "--gfx1250-static-row246-mixed-whole"
            modes = (base, base + "-reject")
        elif profile == "mixed-batched-kk":
            modes = ("--gfx1250-row246-equality-grid3", "--gfx1250-row246-equality-reject")
        elif profile == "whole-batched-kk":
            modes = ("--gfx1250-row246-equality-grid2-unmapped",
                     "--gfx1250-row246-equality-grid2-reject-null-synchronizer")
        elif profile == "grid96-batched-kk":
            modes = ("--gfx1250-row246-equality-default-96", "--gfx1250-row246-equality-default-96-reject")
        elif profile == "grid4096-batched-kk":
            modes = ("--gfx1250-row246-equality-no-workspace",
                     "--gfx1250-row246-equality-no-workspace-reject-null-synchronizer")
        elif parallel:
            base = "--gfx1250-row246-" + profile.removesuffix("-kk")
            modes = (base, base + "-reject")
            if multi or profile.removesuffix("-kk") in GFX1250_STATIC_PARALLEL_TAILS:
                modes += (base + "-prefixes",)
        elif profile == "cross-tile":
            modes += (fixture + "-edge",)
        elif profile in ("cross-tile-tails", "cross-tile-tails-kk"):
            row = 246 if profile.endswith("-kk") else 26
            base = f"--gfx1250-static-row{row}-cross-tile"
            modes = (base,) + tuple(base + suffix for suffix in ("-k-tail", "-n-tail", "-kn-tail", "-kn-tail-reject"))
        for mode in modes:
            command = [*launch, mode]
            if parallel and mode == modes[0] and args.rocjitsu_converter:
                command.append(args.rocjitsu_converter)
            subprocess.run(command, check=True, env=env)


def verify_gfx1250_row641(args, work):
    target = "gfx1250"
    tree = "k0-32x146-wmma32-static-row641-grid5-kk"
    parallel = "k0-32x146-wmma32-static-row641-grid95-kk"
    main_prefix = "tensilelite_stream_k_static_wmma_"
    tree_symbol = main_prefix + "tree_32x146_k10243_kk"
    parallel_symbol = main_prefix + "parallel_32x146_k10243_kk"
    converter_symbol = "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW4"
    abi_fields = ("kernarg_segment_size", "kernarg_segment_align", "max_flat_workgroup_size", "wavefront_size")

    def main_abi(metadata):
        return metadata["version"], metadata["args"], tuple(metadata["kernel"][field] for field in abi_fields)

    def build(configuration, command, symbol, stem):
        first, second = (work / f"{stem}-{index}.s" for index in (0, 1))
        for source in (first, second):
            subprocess.run([args.program, command, configuration, "--target", target, "--output", source], check=True)
            obj = source.with_suffix(".o")
            dump = assemble(args, source, obj, target=target)
            image = source.with_suffix(".hsaco")
            subprocess.run([args.ld_lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
            notes = subprocess.check_output([args.llvm_readobj, "--notes", image], text=True)
            if command == "--emit-converter":
                verify_gfx1250_converter_metadata(dump, symbol)
                verify_gfx1250_converter_metadata(notes, symbol)
            else:
                object_abi = verify_gfx1250_static_metadata(dump, symbol)
                linked_abi = metadata_contract(notes)
                if object_abi != linked_abi:
                    raise ValueError(f"{configuration} changed its argument metadata during linking")
        for suffix in (".s", ".o", ".hsaco"):
            require_equal_bytes(first.with_suffix(suffix).read_bytes(), second.with_suffix(suffix).read_bytes(),
                                f"{configuration} {command} repeat {suffix}")
        return first.with_suffix(".hsaco"), notes

    tree_image, tree_notes = build(tree, "--emit-config", tree_symbol, "tree")
    parallel_image, parallel_notes = build(parallel, "--emit-config", parallel_symbol, "parallel")
    converter_image, _ = build(parallel, "--emit-converter", converter_symbol, "converter")
    expected_main = main_abi(metadata_contract(parallel_notes))
    if main_abi(metadata_contract(tree_notes)) != expected_main:
        raise ValueError("row641 changed the common v3 launch ABI between grid 5 and grid 95")
    rejected = work / "rejected.s"
    for command, profile, processor in (("--emit-config", parallel, "gfx942"),
                                       ("--emit-config", tree, "gfx950"),
                                       ("--emit-converter", tree, target)):
        result = subprocess.run([args.program, command, profile, "--target", processor, "--output", rejected],
                                capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"row641 unexpectedly admitted {command} {profile} on {processor}")
    if not args.rocjitsu_runner:
        return

    env = dict(os.environ, TL_ROCJITSU_CHECK_BUFFERS="1")
    runner = [args.rocjitsu_runner, args.rocjitsu_config]

    def replay(image, symbol, mode, *fields):
        return subprocess.check_output([*runner, image, symbol, mode, *fields], text=True, env=env)

    native = args.rocjitsu_native_main
    native_conversion = args.rocjitsu_converter
    if native:
        for image, expected_hash in (
            (native, "b8ed35d7636c63dfd1edbf7c4ca310d42266b218d437f1c7d13e18e8f96ad5b8"),
            (native_conversion, "07661366263396fc9c688df4d4e9d14d447ad0098b41809eceedae9ea65e5b77"),
        ):
            if sha256(image.read_bytes()).hexdigest() != expected_hash:
                raise ValueError(f"{image} is not the pinned row641 code object")
        native_main = metadata_contract(subprocess.check_output([args.llvm_readobj, "--notes", native], text=True))
        native_symbol = native_main["kernel"]["name"]
        if main_abi(native_main) != expected_main:
            raise ValueError("row641 linked main argument metadata differs from the pinned original")
        all_notes = subprocess.check_output([args.llvm_readobj, "--notes", native_conversion], text=True)
        blocks = re.findall(r"^  - \..*?(?=^  - \.|^\.\.\.$)", all_notes, flags=re.M | re.S)
        selected = [block for block in blocks if re.search(
            rf"^    \.name: +{re.escape(converter_symbol)}$", block, flags=re.M)]
        if len(selected) != 1:
            raise ValueError("the pinned archive lacks the PostGSU16 VW4 converter")
        verify_gfx1250_converter_metadata(selected[0], converter_symbol)

    for a in ("dense", "padded"):
        for b in ("dense", "padded"):
            tree_report = replay(tree_image, tree_symbol, "--row641", "tree", a, b)
            parallel_report = replay(parallel_image, parallel_symbol, "--row641", "95", a, b, converter_image)
            if native:
                if tree_report != replay(native, native_symbol, "--row641", "tree", a, b):
                    raise ValueError(f"grid 5 native and LLVM replay differ for {a}/{b} pitches")
                if parallel_report != replay(native, native_symbol, "--row641", "95", a, b, native_conversion):
                    raise ValueError(f"grid 95 native and LLVM replay differ for {a}/{b} pitches")
            print(tree_report + parallel_report, end="")
    for prefix in ("1", "19", "20", "76", "77", "94"):
        report = replay(parallel_image, parallel_symbol, "--row641", prefix, "dense", "dense")
        if native and report != replay(native, native_symbol, "--row641", prefix, "dense", "dense"):
            raise ValueError(f"row641 native and LLVM grid 95 prefixes differ at {prefix}")
        print(report, end="")
    print(replay(tree_image, tree_symbol, "--row641-reject", "tree", "dense", "dense"), end="")
    print(replay(parallel_image, parallel_symbol, "--row641-reject", "95", "dense", "dense"), end="")
    ordered = replay(converter_image, converter_symbol, "--row641-converter")
    if native and ordered != replay(native_conversion, converter_symbol, "--row641-converter"):
        raise ValueError("row641 native and LLVM ordered 19-plane conversion differ")
    print(ordered + replay(converter_image, converter_symbol, "--row641-converter-reject"), end="")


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
            175: "k0-64x32-sk5-split4-depth128", 181: "k0-32x32-sk5-split4-depth128",
            180: "k0-32x64-sk5-split4-depth128-hss-kn"},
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
    source = catalog.read_text()
    row180_faults = {
        "b-width": ("VectorWidthB: 2", "VectorWidthB: 1"),
        "mapping": ("WorkGroupMapping: 0", "WorkGroupMapping: 1"),
        "prefetch": ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"),
        "packet": ("UseUniversalArgs: true", "UseUniversalArgs: true\n    KernArgsVersion: 2"),
    }
    rejected = work / "rejected.s"
    for label, (old, new) in row180_faults.items():
        fixture = work / f"origami-row180-wrong-{label}.yaml"
        fixture.write_text(source.replace(old, new))
        result = subprocess.run([args.program, "--emit-k0-yaml", fixture, "--output", rejected,
                                 "--solution-index", "180", "--stream-k-parts", "4"],
                                capture_output=True, text=True)
        if result.returncode == 0 or rejected.exists():
            raise ValueError(f"Stream-K HSS row 180 accepted the wrong {label}")
    for fixture, options in (
        (catalog, ["--solution-index", "31"]),
        (catalog, ["--stream-k-parts", "3"]),
        (catalog, ["--solution-index", "111", "--stream-k-parts", "2"]),
        (catalog, ["--solution-index", "31", "--stream-k-parts", "4"]),
        (catalog, ["--solution-index", "170", "--stream-k-parts", "3"]),
        (catalog, ["--solution-index", "180", "--stream-k-parts", "3"]),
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
    source = defaults.replace("  DataType: 4\n", "  DataType: 7\n") + """\
Solutions:
- SolutionIndex: 162
  SolutionUID: 0uR2gHotteih
  DepthU: 128
  StaggerUStride: 256
- SolutionIndex: 175
  SolutionUID: 0uR2gHovgmg0
  MacroTile0: 64
  MIWaveTile: [2, 1]
  DepthU: 128
  StaggerUStride: 256
  GlobalWriteVectorWidth: 2
  StoreVectorWidth: 2
  VectorWidthA: 2
- SolutionIndex: 180
  SolutionUID: 0uR2gHoun4Z3
  MacroTile0: 32
  MacroTile1: 64
  MIWaveTile: [1, 2]
  DepthU: 128
  StaggerUStride: 256
  VectorWidthB: 2
"""
    catalog = work / "origami-bss.yaml"
    catalog.write_text(source)
    schedule = ["--stream-k-parts", "4"]
    inspected = json.loads(subprocess.check_output(
        [args.program, "--inspect-k0-yaml", catalog, *schedule], text=True))
    profiles = {
        162: "k0-160x32-sk5-split4-depth128-bf16",
        175: "k0-64x32-sk5-split4-depth128-bf16",
        180: "k0-32x64-sk5-split4-depth128-bss-kn",
    }
    for row, (expected_index, configuration) in zip(inspected["solutions"], profiles.items(), strict=True):
        if (row["status"], row["solution_index"], row["configuration"],
            row["ab_format"], row["cd_format"], row["kernarg_bytes"]) != (
            "accepted", expected_index, configuration, "bf16", "f32", 216,
        ):
            raise ValueError(f"Stream-K BSS row {expected_index} reported {row}")
        output = work / f"catalog-bss-{expected_index}.s"
        emit = [args.program, "--emit-k0-yaml", catalog, "--output", output,
                "--solution-index", str(expected_index), *schedule]
        subprocess.run(emit, check=True)
        named = work / f"{configuration}-0.s"
        require_equal_bytes(named.read_bytes(), output.read_bytes(), f"Stream-K BSS catalog row {expected_index}")
        output.unlink()
        mutations = (("DataType: 7", "DataType: 4"),)
        if expected_index == 175:
            mutations += (("VectorWidthA: 2", "VectorWidthA: 1"),
                          ("SolutionUID: 0uR2gHovgmg0", "SolutionUID: 0uR2gHqmFjLY"))
        if expected_index == 180:
            mutations += (("VectorWidthB: 2", "VectorWidthB: 1"),
                          ("SolutionUID: 0uR2gHoun4Z3", "SolutionUID: 0uR2gHqlaUIP"),
                          ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"))
        for old, new in mutations:
            catalog.write_text(source.replace(old, new))
            result = subprocess.run(emit, capture_output=True, text=True)
            if result.returncode == 0 or output.exists():
                raise ValueError(f"Stream-K BSS row {expected_index} accepted {new}")
        catalog.write_text(source)


def verify_hhs_catalog(args, work):
    fixture = Path(__file__).parent / "tests" / "fixtures" / "gfx950-stream-k-origami.yaml"
    defaults = fixture.read_text().split("Solutions:\n", 1)[0]
    source = defaults.replace("  DestDataType: 0\n", "  DestDataType: 4\n")
    source = source.replace("  BiasDataTypeList: [0]\n", "  BiasDataTypeList: [0, 4]\n") + """\
Solutions:
- SolutionIndex: 161
  SolutionUID: 0uR2gHqZED0p
  DepthU: 128
  StaggerUStride: 256
- SolutionIndex: 165
  SolutionUID: 0uR2gHqZunlH
  MacroTile0: 128
  MIWaveTile: [4, 1]
  DepthU: 128
  StaggerUStride: 256
  GlobalWriteVectorWidth: 4
  StoreVectorWidth: 4
  VectorWidthA: 4
- SolutionIndex: 174
  SolutionUID: 0uR2gHqai5wH
  MacroTile0: 64
  MIWaveTile: [2, 1]
  DepthU: 128
  StaggerUStride: 256
  GlobalWriteVectorWidth: 2
  StoreVectorWidth: 2
  VectorWidthA: 2
- SolutionIndex: 180
  SolutionUID: 0uR2gHqaPdee
  MacroTile0: 32
  MIWaveTile: [1, 1]
  DepthU: 128
  StaggerUStride: 256
  VectorWidthB: 1
- SolutionIndex: 179
  SolutionUID: 0uR2gHqaNaSz
  MacroTile0: 32
  MacroTile1: 64
  MIWaveTile: [1, 2]
  DepthU: 128
  StaggerUStride: 256
  VectorWidthB: 2
"""
    catalog = work / "origami-hhs.yaml"
    catalog.write_text(source)
    schedule = ["--stream-k-parts", "4"]
    inspected = json.loads(subprocess.check_output(
        [args.program, "--inspect-k0-yaml", catalog, *schedule], text=True))
    profiles = {
        161: "k0-160x32-sk5-split4-depth128-hhs",
        165: "k0-128x32-sk5-split4-depth128-hhs",
        174: "k0-64x32-sk5-split4-depth128-hhs",
        180: "k0-32x32-sk5-split4-depth128-hhs-kn",
        179: "k0-32x64-sk5-split4-depth128-hhs-kn",
    }
    accepted = {row["solution_index"]: row for row in inspected["solutions"] if row["status"] == "accepted"}
    if accepted.keys() != profiles.keys():
        raise ValueError(f"Stream-K HHS admitted {sorted(accepted)}, expected {sorted(profiles)}")
    for expected_index, configuration in profiles.items():
        row = accepted[expected_index]
        if (row["configuration"], row["ab_format"], row["cd_format"], row["launch_abi"],
            row["argument_fields"], row["kernarg_bytes"], row["stream_k_parts"], row["stream_k_schedule"]) != (
                configuration, "f16", "f16", "standalone-v3-216", 41, 216, 4, "all-split"
        ):
            raise ValueError(f"Stream-K HHS row {expected_index} reported {row}")
        output = work / f"catalog-hhs-{expected_index}.s"
        emit = [args.program, "--emit-k0-yaml", catalog, "--output", output,
                "--solution-index", str(expected_index), *schedule]
        subprocess.run(emit, check=True)
        named = work / f"{configuration}-0.s"
        require_equal_bytes(named.read_bytes(), output.read_bytes(), f"Stream-K HHS catalog row {expected_index}")
        output.unlink()
        mutations = (("DestDataType: 4", "DestDataType: 0"),
                     ("BiasDataTypeList: [0, 4]", "BiasDataTypeList: [0, 7]"))
        if expected_index == 161:
            mutations += (("SolutionUID: 0uR2gHqZED0p", "SolutionUID: 0uR2gHotteih"),)
        elif expected_index in (165, 174):
            packing = 4 if expected_index == 165 else 2
            mutations += ((f"VectorWidthA: {packing}", "VectorWidthA: 1"),)
        else:
            width = 2 if expected_index == 179 else 1
            uid = "0uR2gHqaNaSz" if expected_index == 179 else "0uR2gHqaPdee"
            mutations += (
                (f"SolutionUID: {uid}", "SolutionUID: unverified"),
                ("UseUniversalArgs: true", "UseUniversalArgs: true\n    KernArgsVersion: 2"),
                (f"VectorWidthB: {width}", f"VectorWidthB: {3 - width}"),
                ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"),
                ("StoreVectorWidth: 1", "StoreVectorWidth: 2"),
            )
        for old, new in mutations:
            catalog.write_text(source.replace(old, new))
            result = subprocess.run(emit, capture_output=True, text=True)
            if result.returncode == 0 or output.exists():
                raise ValueError(f"Stream-K HHS row {expected_index} accepted {new}")
        catalog.write_text(source)

    bbs = work / "origami-bbs-held.yaml"
    bbs.write_text(defaults.replace("  DataType: 4\n", "  DataType: 7\n")
                   .replace("  DestDataType: 0\n", "  DestDataType: 7\n")
                   .replace("  BiasDataTypeList: [0]\n", "  BiasDataTypeList: [0, 7]\n") + """\
Solutions:
- SolutionIndex: 181
  SolutionUID: 0uR2gHomdzRs
  MacroTile0: 32
  MIWaveTile: [1, 1]
  DepthU: 128
  StaggerUStride: 256
""")
    refused = work / "held-stream-k-catalog.s"
    for fixture, index, options in (
        (bbs, 181, schedule), (catalog, 180, []),
        (catalog, 179, ["--stream-k-parts", "3"]),
        (catalog, 180, ["--stream-k-parts", "2"]), (catalog, 180, ["--stream-k-parts", "3"]),
        (catalog, 180, [*schedule, "--launch-abi", "standalone-v3-216"]),
    ):
        result = subprocess.run([args.program, "--emit-k0-yaml", fixture, "--output", refused,
                                 "--solution-index", str(index), *options], capture_output=True, text=True)
        if result.returncode == 0 or refused.exists():
            raise ValueError(f"Stream-K catalog {fixture.name} row {index} accepted {options}")


def verify_stream_k_operand_catalog(args, work, *, a_free=False):
    fixture = Path(__file__).parent / "tests" / "fixtures" / "gfx950-stream-k-origami.yaml"
    defaults = fixture.read_text().split("Solutions:\n", 1)[0]
    source = defaults.replace("  IndexAssignmentsB: [1, 3, 2]\n", "  IndexAssignmentsB: [3, 1, 2]\n")
    source = source.replace("  TransposeB: true\n", "  TransposeB: false\n")
    index, uid, layout, a_axis = 169, "0uR2gHv9yHsG", "b-k", "K"
    if a_free:
        source = source.replace("  IndexAssignmentsA: [3, 0, 2]\n", "  IndexAssignmentsA: [0, 3, 2]\n")
        source = source.replace("  TransposeA: true\n", "  TransposeA: false\n")
        index, uid, layout, a_axis = 158, "0uR2gHnfFCIg", "a-free-b-k", "M"
    source += f"""\
Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  DepthU: 128
  StaggerUStride: 256
"""
    catalog = work / f"origami-hss-{layout}.yaml"
    catalog.write_text(source)
    schedule = ["--stream-k-parts", "4"]
    inspected = json.loads(subprocess.check_output(
        [args.program, "--inspect-k0-yaml", catalog, *schedule], text=True))
    row, = inspected["solutions"]
    if (row["status"], row["solution_index"], row["a_contiguous_axis"], row["b_contiguous_axis"],
        row["argument_fields"], row["kernarg_bytes"]) != ("accepted", index, a_axis, "K", 41, 216):
        raise ValueError(f"Stream-K HSS {layout} row {index} reported {row}")
    output = work / f"catalog-hss-{layout}-{index}.s"
    emit = [args.program, "--emit-k0-yaml", catalog, "--output", output, "--solution-index", str(index), *schedule]
    subprocess.run(emit, check=True)
    named = work / f"k0-160x32-sk5-split4-depth128-{layout}-0.s"
    require_equal_bytes(named.read_bytes(), output.read_bytes(), f"Stream-K HSS {layout} catalog row {index}")
    output.unlink()
    mutations = (("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]"),
                 ("TransposeB: false", "TransposeB: true"),
                 (f"SolutionUID: {uid}", "SolutionUID: 0uR2gHqkyVkt"))
    if a_free:
        mutations += (("IndexAssignmentsA: [0, 3, 2]", "IndexAssignmentsA: [3, 0, 2]"),
                      ("TransposeA: false", "TransposeA: true"))
    for old, new in mutations:
        catalog.write_text(source.replace(old, new))
        result = subprocess.run(emit, capture_output=True, text=True)
        if result.returncode == 0 or output.exists():
            raise ValueError(f"Stream-K HSS {layout} row {index} accepted {new}")


def verify_stream_k_layout_catalog(args, work):
    fixture = Path(__file__).parent / "tests" / "fixtures" / "gfx950-stream-k-origami.yaml"
    defaults = fixture.read_text().split("Solutions:\n", 1)[0]
    profiles = (
        (32, 32, "bss", "kk", 195, "0uR2gHsICB8R"),
        (32, 32, "bss", "kn", 181, "0uR2gHouoP0m"),
        (32, 32, "bss", "mk", 181, "0uR2gHlgpu48"),
        (32, 32, "bss", "mn", 164, "0uR2gHiw64Dy"),
        (32, 32, "hss", "kk", 195, "0uR2gHvB1VIV"),
        (32, 32, "hss", "mk", 181, "0uR2gHnfKeL5"),
        (32, 32, "hss", "mn", 164, "0uR2gHkR1xdE"),
        (32, 64, "hss", "mn", 163, "0uR2gHkREFfz"),
        (32, 64, "hss", "mk", 180, "0uR2gHnfJ0GR"),
        (32, 64, "bss", "mn", 163, "0uR2gHivu6oZ"),
        (32, 64, "bss", "mk", 180, "0uR2gHlgsENA"),
        (32, 64, "hss", "kk", 194, "0uR2gHvBSk5S"),
        (32, 64, "bss", "kk", 194, "0uR2gHsI4Woz"),
    )
    for rows, columns, precision, axes, index, uid in profiles:
        source = defaults.replace("  DataType: 4\n", "  DataType: 7\n") if precision == "bss" else defaults
        if axes[0] == "m":
            source = (source.replace("IndexAssignmentsA: [3, 0, 2]", "IndexAssignmentsA: [0, 3, 2]")
                      .replace("TransposeA: true", "TransposeA: false"))
        if axes[1] == "k":
            source = (source.replace("IndexAssignmentsB: [1, 3, 2]", "IndexAssignmentsB: [3, 1, 2]")
                      .replace("TransposeB: true", "TransposeB: false"))
        source += f"""Solutions:
- SolutionIndex: {index}
  SolutionUID: {uid}
  MacroTile0: {rows}
  MIWaveTile: [{rows // 32}, {columns // 32}]
  DepthU: 128
  StaggerUStride: 256
"""
        if columns == 64:
            source += "  MacroTile1: 64\n  VectorWidthB: 2\n"
        configuration = f"k0-{rows}x{columns}-sk5-split4-depth128-{precision}-{axes}"
        catalog = work / f"{configuration}.yaml"
        catalog.write_text(source)
        schedule = ["--stream-k-parts", "4"]
        inspected = json.loads(subprocess.check_output([args.program, "--inspect-k0-yaml", catalog, *schedule]))
        row, = inspected["solutions"]
        expected = ("accepted", configuration, 216, 41, axes[0].upper(), axes[1].upper())
        if tuple(row[key] for key in ("status", "configuration", "kernarg_bytes", "argument_fields",
                                     "a_contiguous_axis", "b_contiguous_axis")) != expected:
            raise ValueError(f"Profile {configuration} selected the wrong contract: {row}")
        output, named = (work / f"{configuration}-{arm}.s" for arm in ("yaml", "named"))
        emit = [args.program, "--emit-k0-yaml", catalog, "--output", output, "--solution-index", str(index)]
        subprocess.run([*emit, *schedule], check=True)
        subprocess.run([args.program, "--emit-config", configuration, "--target", "gfx950", "--output", named],
                       check=True)
        require_equal_bytes(output.read_bytes(), named.read_bytes(), configuration)
        output.unlink()
        mutations = ((uid, "unverified"),
                     (f"MIWaveTile: [{rows // 32}, {columns // 32}]", "MIWaveTile: [5, 1]"),
                     ("StoreVectorWidth: 1", "StoreVectorWidth: 2"),
                     ("IndexAssignmentsA: [0, 3, 2]" if axes[0] == "m" else "IndexAssignmentsA: [3, 0, 2]",
                      "IndexAssignmentsA: [3, 0, 2]" if axes[0] == "m" else "IndexAssignmentsA: [0, 3, 2]"),
                     ("IndexAssignmentsB: [3, 1, 2]" if axes[1] == "k" else "IndexAssignmentsB: [1, 3, 2]",
                      "IndexAssignmentsB: [1, 3, 2]" if axes[1] == "k" else "IndexAssignmentsB: [3, 1, 2]"))
        if columns == 64:
            mutations += (("VectorWidthB: 2", "VectorWidthB: 1"),
                          ("WorkGroupMapping: 0", "WorkGroupMapping: 1"),
                          ("PrefetchGlobalRead: 2", "PrefetchGlobalRead: 1"),
                          ("UseUniversalArgs: true", "UseUniversalArgs: true\n    KernArgsVersion: 2"))
        if columns == 64 and precision == "bss":
            mutations += (("  DataType: 7\n", "  DataType: 4\n"),)
        for old, new in mutations:
            catalog.write_text(source.replace(old, new))
            failed = subprocess.run([*emit, *schedule], capture_output=True)
            if failed.returncode == 0 or output.exists():
                raise ValueError(f"Profile {configuration} accepted {new!r}")
        catalog.write_text(source)
        if columns == 64 and axes in ("mk", "kk"):
            wrong_b = source.replace("IndexAssignmentsB: [3, 1, 2]", "IndexAssignmentsB: [1, 3, 2]")
            catalog.write_text(wrong_b.replace("TransposeB: false", "TransposeB: true"))
            failed = subprocess.run([*emit, *schedule], capture_output=True, text=True)
            if (failed.returncode == 0 or output.exists()
                    or "verified input types, layout" not in failed.stderr):
                raise ValueError(f"Profile {configuration} accepted N-contiguous B: {failed.stderr}")
            catalog.write_text(source)
        failed = subprocess.run([*emit, "--stream-k-parts", "3"], capture_output=True)
        if failed.returncode == 0 or output.exists():
            raise ValueError(f"Profile {configuration} accepted three partials")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compact-lds", action="store_true", help="Expect unpadded K0 LDS staging.")
    static_profile = parser.add_mutually_exclusive_group()
    for profile in ("row641", "pair", "three", "cross-tile", "cross-tile-tails", "mixed-whole", "pair-kk", "cross-tile-kk", "cross-tile-tails-kk", "mixed-whole-kk", "mixed-batched-kk", "whole-batched-kk", "grid96-batched-kk", "grid4096-batched-kk", "parallel-kk", "parallel12-kk", "parallel16-kk", "parallel64-kk", "parallel96-kk", "parallel63-kk", "parallel63x33-kk", "parallel-k4097-kk", "parallel12-k6145-kk", "parallel16-k8193-kk", "parallel17-k8641-kk", *GFX1250_STATIC_ROW39, "parallel-converter", "parallel16-converter", "parallel64-converter", "parallel96-converter", "parallel63-converter", "parallel63x33-converter", "parallel-k4097-converter", "parallel12-k6145-converter", "parallel16-k8193-converter", "parallel17-k8641-converter"):
        static_profile.add_argument("--gfx1250-static-" + profile, action="store_const",
                                    const=profile, dest="gfx1250_static_profile")
    for name in ("program", "llvm-mc", "llvm-readobj"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("rocjitsu-runner", "rocjitsu-config", "ld-lld"):
        parser.add_argument("--" + name, type=Path)
    parser.add_argument("--rocjitsu-converter", type=Path)
    parser.add_argument("--rocjitsu-native-main", type=Path)
    args = parser.parse_args()
    row641 = args.gfx1250_static_profile == "row641"
    replay = (args.rocjitsu_runner, args.rocjitsu_config, args.ld_lld)
    if (any(replay[:2]) or (args.ld_lld and not row641)) and not all(replay):
        parser.error("rocJitsu replay requires a runner, a simulator configuration and LLD")
    if row641 and (not args.ld_lld or bool(args.rocjitsu_native_main) != bool(args.rocjitsu_converter)):
        parser.error("row641 requires LLD and accepts the pinned native main and converter together")
    if args.rocjitsu_native_main and (not all(replay) or
            not (row641 or args.gfx1250_static_profile in GFX1250_STATIC_ROW39)):
        parser.error("the pinned gfx1250 main requires a row39 or row641 replay profile")
    with TemporaryDirectory(prefix="tl-stream-k-") as directory:
        work = Path(directory)
        if row641:
            verify_gfx1250_row641(args, work)
            return
        if args.gfx1250_static_profile:
            if args.gfx1250_static_profile.endswith("-converter"):
                verify_gfx1250_static_parallel_converter(args, work, args.gfx1250_static_profile)
            else:
                verify_gfx1250_static_partials(args, work, args.gfx1250_static_profile)
            return
        for profile in ("static", "persistent", "tree-pair", "dynamic", "dynamic-pair", "split2",
                        "mixed-split2", "split3", "split3-depth64", "split2-depth128",
                        "split3-depth128", "split4-depth128"):
            verify_named_profile(args, work, profile)
        for experiment in ("wide128", "prefetch2", "wide128-prefetch2", "wide128-panel64",
                           "wide128-panel64-fragment-phi", "wide128-panel64-fragment-phi-transpose",
                           "wide128-panel64-fragment-phi-transpose-global-b",
                           "wide128-panel64-fragment-phi-transpose-global-b-pad-a32",
                           "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr1",
                           "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate",
                           "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate-bounded-a",
                           "wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate-bounded-a-lds-a-offsets"):
            verify_named_profile(args, work, "split4-depth128", experiment)
        for tile_rows in (128, 96, 64, 32):
            verify_named_profile(args, work, "split4-depth128", tile_rows=tile_rows)
        for input_encoding in ("f16", "bf16"):
            for operands in ("", "b-k", "a-free-b-k", "a-free"):
                verify_named_profile(args, work, "split4-depth128", tile_rows=32, tile_columns=64,
                                     input_encoding=input_encoding, operand_layout=operands)
        for columns in (32, 64):
            verify_named_profile(args, work, "split4-depth128", tile_rows=32, tile_columns=columns, output_encoding="f16")
        for layout in ("a-free", "a-free-b-k"):
            verify_named_profile(args, work, "split4-depth128", "packed-workspace", tile_rows=32,
                                 tile_columns=64, output_encoding="f16", operand_layout=layout)
        verify_named_profile(args, work, "split4-depth128", tile_rows=128, output_encoding="f16")
        vector_workspace = verify_named_profile(args, work, "split4-depth128", "workspace-vector",
                                                tile_rows=128, output_encoding="f16")
        quad_workspace = verify_named_profile(args, work, "split4-depth128", "workspace-quad",
                                              tile_rows=128, output_encoding="f16")
        lds_wait = r"^\s*s_waitcnt[^\n]*\blgkmcnt\("
        if len(re.findall(lds_wait, quad_workspace, re.M)) >= len(re.findall(lds_wait, vector_workspace, re.M)):
            raise ValueError("Quad-permute did not reduce packed workspace lgkmcnt waits")
        wide_quad_workspace = verify_named_profile(args, work, "split4-depth128", "wide128-workspace-quad",
                                                   tile_rows=128, output_encoding="f16")
        vector_load = r"^\s*(?:global|flat|buffer)_load_(?:dwordx4|b128) "
        if len(re.findall(vector_load, wide_quad_workspace, re.M)) <= len(re.findall(vector_load, quad_workspace, re.M)):
            raise ValueError("Wide operand staging did not add 128-bit operand loads alongside quad workspace reads")
        for profile in ("split4-depth128", "mixed-split4-depth128"):
            for operands in ("", "b-k", "a-free-b-k", "a-free"):
                verify_named_profile(args, work, profile, tile_rows=32, input_encoding="bf16",
                                     output_encoding="bf16", operand_layout=operands)
        verify_named_profile(args, work, "split4-depth128", input_encoding="bf16")
        verify_named_profile(args, work, "split4-depth128", tile_rows=64, input_encoding="bf16")
        verify_named_profile(args, work, "split4-depth128", tile_rows=128, input_encoding="bf16")
        verify_named_profile(args, work, "split4-depth128", "workspace-quad", tile_rows=128, input_encoding="bf16")
        verify_named_profile(args, work, "split4-depth128", output_encoding="f16")
        verify_named_profile(args, work, "split4-depth128", tile_rows=64, output_encoding="f16")
        verify_named_profile(args, work, "split4-depth128", operand_layout="b-k")
        verify_named_profile(args, work, "split4-depth128", operand_layout="a-free-b-k")
        verify_catalog_guard(args, work)
        verify_stream_k_catalog(args, work)
        verify_bf16_catalog(args, work)
        verify_hhs_catalog(args, work)
        verify_stream_k_operand_catalog(args, work)
        verify_stream_k_operand_catalog(args, work, a_free=True)
        verify_stream_k_layout_catalog(args, work)


if __name__ == "__main__":
    main()
