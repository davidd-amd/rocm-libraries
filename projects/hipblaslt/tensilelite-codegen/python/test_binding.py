# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
import ast
from collections import namedtuple
from hashlib import sha256
import importlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zlib


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def require_diagnostic(package, request, error_type, message):
    try:
        package.generate(request)
    except error_type as error:
        require(type(error) is error_type and str(error) == message, repr(error))
    else:
        raise AssertionError(f"Expected {error_type.__name__}: {message}")


def compare_worker_adapter(worker_source, request, assembly):
    worker = importlib.import_module("tensilelite_codegen_probe.worker")
    source = ast.parse(worker_source.read_text(encoding="utf-8"))
    definition = next(
        item
        for item in source.body
        if isinstance(item, ast.ClassDef) and item.name == "KernelCodeGenResult"
    )
    fields = tuple(
        item.target.id for item in definition.body if isinstance(item, ast.AnnAssign)
    )
    require(len(fields) == 15, "Pinned worker result no longer has 15 fields")
    record = namedtuple("KernelCodeGenResult", fields)
    metadata = record(
        0,
        None,
        "example header",
        "legacy_file_base",
        None,
        (9, 5, 0),
        64,
        -7,
        2,
        0,
        None,
        0,
        None,
        None,
        4,
    )
    result = worker.generate_for_worker(request, metadata)
    require(type(result) is record, "Worker result type changed")
    require(
        type(result.src) is str and result.src.encode() == assembly,
        "Wrong worker source",
    )
    require(result._replace(src=None) == metadata, "Worker metadata changed")
    compressed = worker.generate_for_worker(
        request, metadata, compress_source=lambda text: zlib.compress(text.encode())
    )
    require(
        zlib.decompress(compressed.src) == assembly, "Wrong compressed worker source"
    )
    require(
        compressed._replace(src=None) == metadata, "Compressed worker metadata changed"
    )


def compare_product_profiles(extension, generator, output_dir):
    profiles = extension.ordinary_profile_id
    cases = (
        ("product-k0", profiles.product_k0, 12672, 452, (32, 32, 32), 256),
        ("k0-32x16", profiles.k0_32x16, 7424, 456, (32, 16, 32), 128),
    )
    for name, profile, lds, clocks, tile, threads in cases:
        direct = output_dir / f"{name}.s"
        subprocess.run([generator, "--emit-config", name, "--output", direct], check=True)
        oracle = direct.read_bytes()
        export = re.search(rb"^\.globl (\S+)$", oracle, re.MULTILINE)
        require(export is not None, f"{name}: missing assembly export")
        symbol = export[1].decode("ascii")
        result = extension.generate_product(symbol, profile)
        text, emitted, target, wavefront, lds_bytes, fields, *facts = result
        require(text == oracle, f"{name}: binding assembly differs from C++ CLI")
        require(
            (emitted, target, wavefront, lds_bytes) == (symbol, "gfx950", 64, lds),
            f"{name}: incorrect generation metadata",
        )
        require(
            len(fields) == 33 and fields["batchOffsetB"] == "uint64",
            f"{name}: incorrect ordinary launch fields",
        )
        require(
            facts == [8, 2, clocks, 2, 0, None, tile, threads],
            f"{name}: incorrect worker facts",
        )
        if profile == profiles.product_k0:
            require(extension.generate_product(symbol) == result, "Product default changed")
    try:
        extension.generate_product("kernel", "k0-32x16")
    except TypeError:
        pass
    else:
        raise AssertionError("Binding accepted an untyped profile")


def compare_package(prefix, generator, output_dir, worker_source, product_profiles):
    sys.path.insert(0, str(prefix))
    package = importlib.import_module("tensilelite_codegen_probe")
    extension = importlib.import_module("tensilelite_codegen_probe._probe")
    for module in (package, extension):
        origin = Path(module.__file__).resolve()
        require(
            origin.is_relative_to(prefix), f"Imported outside test install: {origin}"
        )
        print(
            f"{module.__name__}: {origin} sha256={sha256(origin.read_bytes()).hexdigest()}"
        )

    request = package.GenerationRequest("compute")
    expected_request = package.GenerationRequest(
        probe="compute", target="gfx950", wavefront_size=64
    )
    expected_symbol = "native_mfma_normal_probe_not_k0"
    expected_argument = package.ArgumentField("A", 32, 8, "f16", "global_buffer")
    result = package.generate(request)
    del request
    other = package.generate(package.GenerationRequest("batched-compute"))
    require(other.symbol == "native_mfma_batched_probe_not_k0", "Wrong alternate probe")

    direct = output_dir / "direct.s"
    subprocess.run([generator, "--emit-compute-probe", str(direct)], check=True)
    oracle = direct.read_bytes()
    (unit,) = result.units
    require(type(result) is package.GenerationResult, "Wrong result type")
    require(
        type(result.request) is package.GenerationRequest, "Dropped normalized request"
    )
    require(result.request == expected_request, "Changed request fields")
    require(result.symbol == expected_symbol, "Wrong exported symbol")
    require(type(unit) is package.SourceUnit, "Wrong source unit type")
    require(
        unit.name == result.entry_unit == f"{expected_symbol}.s", "Wrong entry unit"
    )
    require(unit.language == "amdgpu-assembly", "Wrong source language")
    require(
        unit.dependencies == () and result.diagnostics == (),
        "Unexpected probe dependencies or diagnostics",
    )
    require(
        type(unit.text) is bytes and unit.text == oracle,
        "Binding assembly differs from C++",
    )
    require(
        unit.text != other.units[0].text,
        "Second call did not exercise a distinct request",
    )

    layout = result.argument_layout
    require(type(layout) is package.ArgumentLayout, "Wrong argument layout type")
    require(
        (layout.segment_bytes, layout.segment_alignment) == (176, 8),
        "Wrong segment layout",
    )
    require(expected_argument in layout.fields, "Wrong A metadata")
    field_pattern = (
        rb" +- \.name: '([^']+)'\n +\.size: (\d+)\n +\.offset: (\d+)\n"
        rb" +\.value_kind: (\w+)\n +\.value_type: (\w+)"
    )
    expected_fields = tuple(
        package.ArgumentField(
            name.decode(), int(offset), int(size), value.decode(), kind.decode()
        )
        for name, size, offset, kind, value in re.findall(field_pattern, oracle)
    )
    require(
        len(expected_fields) == 33, f"C++ metadata has {len(expected_fields)} fields"
    )
    require(
        type(layout.fields) is tuple
        and all(type(field) is package.ArgumentField for field in layout.fields),
        "Wrong argument field type",
    )
    require(layout.fields == expected_fields, "Changed argument field list")

    resources = result.resources
    require(type(resources) is package.Resources, "Wrong resource type")
    require(
        all(type(value) is int for value in resources), "Resource values must be ints"
    )
    resource_keys = (
        b".sgpr_count:",
        b".vgpr_count:",
        b".amdhsa_accum_offset",
        b".agpr_count:",
        b".group_segment_fixed_size:",
        b".private_segment_fixed_size:",
        b".max_flat_workgroup_size:",
    )
    expected_resources = tuple(
        int(re.search(rb"^ *" + re.escape(key) + rb" +(\d+)", oracle, re.MULTILINE)[1])
        for key in resource_keys
    )
    require(resources == expected_resources, "Changed resource values")

    require_diagnostic(
        package,
        package.GenerationRequest("compute", target="gfx942"),
        ValueError,
        "target: expected gfx950",
    )
    require_diagnostic(
        package,
        package.GenerationRequest("unknown"),
        ValueError,
        "probe: expected compute or batched-compute",
    )
    require_diagnostic(
        package,
        package.GenerationRequest("compute", wavefront_size=True),
        TypeError,
        "wavefront_size: expected int",
    )
    require_diagnostic(
        package,
        package.GenerationRequest("compute", wavefront_size=32),
        ValueError,
        "wavefront_size: expected 64",
    )
    compare_worker_adapter(worker_source, expected_request, oracle)
    if product_profiles:
        compare_product_profiles(extension, generator, output_dir)
    require(
        not any(
            name == "tensilelite" or name.startswith("tensilelite.") or name == "rocisa"
            for name in sys.modules
        ),
        "Standalone adapter imported the incumbent writer",
    )
    print(
        f"{result.symbol}, assembly sha256={sha256(oracle).hexdigest()}, {len(expected_fields)} fields"
    )
    print(
        "Installed probe matches C++; 15 worker fields and four request diagnostics checked."
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--generator", type=Path, required=True)
    parser.add_argument("--worker-source", type=Path, required=True)
    parser.add_argument("--prefix", type=Path, help="Use a previously installed wheel")
    parser.add_argument("--cmake", type=Path)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--config")
    parser.add_argument("--product-profiles", action="store_true")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="tl21-") as scratch:
        output_dir = Path(scratch)
        if options.prefix:
            prefix = options.prefix.resolve(strict=True)
        else:
            prefix = output_dir / "installed"
            command = [
                str(options.cmake),
                "--install",
                str(options.build),
                "--prefix",
                str(prefix),
                "--component",
                "tl-python-probe",
            ]
            if options.config:
                command.extend(["--config", options.config])
            subprocess.run(command, check=True)
        compare_package(
            prefix,
            options.generator.resolve(strict=True),
            output_dir,
            options.worker_source.resolve(strict=True),
            options.product_profiles,
        )


if __name__ == "__main__":
    main()
