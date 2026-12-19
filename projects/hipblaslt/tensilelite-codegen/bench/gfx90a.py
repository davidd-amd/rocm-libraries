# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build and compare LLVM K0 experiment variants on supported AMDGPU targets."""

import argparse
import csv
from hashlib import sha256
import itertools
import json
import math
import os
from pathlib import Path
import platform
import re
import shutil
import statistics
import subprocess
import sys
from tempfile import TemporaryDirectory
from time import perf_counter_ns

BENCH = Path(__file__).resolve().parent
SOURCE = BENCH.parent
TARGET = "gfx90a"
TARGETS = (TARGET, "gfx942", "gfx950", "gfx1100", "gfx1250")
WAVE32_TARGETS = ("gfx1100", "gfx1250")
SCHEDULERS = ("default", "max-ilp", "iterative-minreg")
DEFAULT_STAGING = ("scalar", "wide")
WIDE_OPERAND = {"wide": "both", "wide-a": "a", "wide-b": "b", "wide-transpose": "both", "wide-lds-transpose": "both"}
PROFILES = (*DEFAULT_STAGING, "scalar-repeat")
CDNA_LDS_COPY = ("register32", "direct32")
GFX950_LDS_COPY = ("register128", "direct128", "interleaved128")

sys.path.insert(0, str(SOURCE))
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor
from test_llvm_gfx1250 import lds_bytes as gfx1250_lds_bytes, verify_staging as verify_gfx1250_staging
from test_llvm_k0_yaml_prefetch import verify_early_publish


def checked(*command):
    subprocess.run(command, check=True)


def digest(path):
    result = sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            result.update(chunk)
    return result.hexdigest()


def commit_id(value):
    if not re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", value):
        raise argparse.ArgumentTypeError("expected a full Git commit ID")
    return value


def source_metadata(archive_commit):
    # Staged cluster archives can have no .git directory. Check that Git
    # tracks this script before using a repository found above the archive.
    git = ["git", "-C", BENCH]
    try:
        subprocess.check_output([*git, "ls-files", "--error-unmatch", "--", "gfx90a.py"],
                                stderr=subprocess.DEVNULL)
        commit = subprocess.check_output([*git, "rev-parse", "--verify", "HEAD^{commit}"],
                                         text=True, stderr=subprocess.DEVNULL).strip()
        dirty = bool(subprocess.check_output(
            ["git", "-C", SOURCE, "status", "--porcelain", "--untracked-files=no", "--", "."]))
    except (FileNotFoundError, subprocess.CalledProcessError):
        if archive_commit is None:
            raise ValueError("--source-commit is required when running from a staged source archive") from None
        return archive_commit, None
    if archive_commit is not None and archive_commit != commit:
        raise ValueError("--source-commit differs from the benchmark checkout's HEAD")
    return commit, dirty


def tool_version(command):
    executable = shutil.which(os.fspath(command))
    if executable is None:
        raise ValueError(f"Cannot find executable {command}")
    output = subprocess.check_output([executable, "--version"], text=True).strip().splitlines()
    if not output:
        raise ValueError(f"{executable} returned no version")
    return {"path": executable, "version": output[0]}


def build_toolchain(args, llvm, config, *, device_clang):
    tools = {
        "cmake": "cmake", "host_cxx": args.compiler, "llvm_config": config,
        "llvm_mc": llvm / "llvm-mc", "llvm_readobj": llvm / "llvm-readobj", "ld_lld": llvm / "ld.lld",
    }
    if device_clang:
        tools["device_clang"] = llvm / "clang++"
    toolchain = {
        "host": {"os": platform.system(), "machine": platform.machine(), "python": platform.python_version()},
        "rocm": str(args.rocm),
        "tools": {name: tool_version(command) for name, command in tools.items()},
    }
    rocm_version = args.rocm / ".info/version"
    if rocm_version.is_file():
        toolchain["rocm_version"] = rocm_version.read_text().strip()
    return toolchain


GFX1250_K0_TILE = {"macro_tile": [32, 32], "threads": 128}
GFX1250_K0_WAVE_TILES = {
    "64x32-wmma32": {"macro_tile": [64, 32], "threads": 128},
    "32x64-wmma32": {"macro_tile": [32, 64], "threads": 128},
    "64x64-wmma32": {"macro_tile": [64, 64], "threads": 128},
}
K0_WIDE_TILE = {"macro_tile": [32, 64], "threads": 512}
K0_WIDE_TILE_256 = {"macro_tile": [32, 64], "threads": 256}
K0_MULTIFRAGMENT_TILES = {
    "64x32-256-mfma32": {"macro_tile": [64, 32], "threads": 256},
    "64x64-256-mfma32": {"macro_tile": [64, 64], "threads": 256},
}
K0_LARGE_TILES = {
    "128x64-512-mfma32": {"macro_tile": [128, 64], "threads": 512},
    "64x128-512-mfma32": {"macro_tile": [64, 128], "threads": 512},
    "128x128-512-mfma32": {"macro_tile": [128, 128], "threads": 512},
}
K0_DIRECT_LARGE_TILES = {
    "256x128-512-mfma32": {"macro_tile": [256, 128], "threads": 512},
    "256x256-1024-mfma32": {"macro_tile": [256, 256], "threads": 1024},
}
K0_WIDE_TILES = (K0_WIDE_TILE, K0_WIDE_TILE_256, *K0_MULTIFRAGMENT_TILES.values(),
                 *K0_LARGE_TILES.values(), *K0_DIRECT_LARGE_TILES.values())
K0_ORIGAMI_TILE_EXTENTS = (32, 64, 96, 128)
K0_ORIGAMI_TILES = tuple({"macro_tile": [rows, columns], "threads": 256}
                         for rows in K0_ORIGAMI_TILE_EXTENTS for columns in K0_ORIGAMI_TILE_EXTENTS)
K0_ORIGAMI_LARGE_TILES = tuple({"macro_tile": [32 * m, 32 * n], "threads": 256}
                              for m in range(1, 9) for n in range(1, 9)
                              if max(m, n) > 4 and m * n <= 16)
K0_PADDED_MFMA32_TILES = (*K0_WIDE_TILES, *K0_ORIGAMI_TILES, *K0_ORIGAMI_LARGE_TILES)
K0_GFX942_DEEP_TILES = (
    *({"macro_tile": [32 * m, 32 * n], "threads": 256, "depth_u": 64}
      for m in range(1, 5) for n in range(1, 5)),
    {"macro_tile": [64, 64], "threads": 256, "depth_u": 128},
)
K0_WIDE_TILE_B_PADDING = 32
K0_WIDE_TILE_PADDING_SWEEP = range(0, 97, 8)


def inspect_image(llvm, image, reference, target, *, lds_layout="padded", geometry=None,
                  staging="scalar", lds_b_padding=K0_WIDE_TILE_B_PADDING, lds_copy=None, prefetch=2):
    info = subprocess.check_output([
        llvm / "llvm-readobj", "--file-headers", "--notes", "--dyn-symbols",
        "--hex-dump=.rodata", image,
    ], text=True)
    if "SharedObject" not in info or f"EF_AMDGPU_MACH_AMDGCN_{target.upper()}" not in info:
        raise ValueError(f"{image.name} is missing the linked {target} ELF target")
    actual = metadata_contract(info)
    expected_kernel = reference["kernel"]
    wave32 = target in WAVE32_TARGETS
    if wave32:
        expected_kernel = expected_kernel | {"max_flat_workgroup_size": "128", "wavefront_size": "32"}
    cdna_tile = geometry in (*K0_PADDED_MFMA32_TILES, *K0_GFX942_DEEP_TILES)
    if cdna_tile:
        expected_kernel = expected_kernel | {"max_flat_workgroup_size": str(geometry["threads"])}
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (actual["args"] != reference["args"] or actual["version"] != reference["version"]
            or any(actual["kernel"][key] != expected_kernel[key] for key in fields)):
        raise ValueError(f"{image.name} differs from the original K0 launch layout")
    descriptor = kernel_descriptor(info)
    if wave32 and descriptor["wave32"] != 1:
        raise ValueError(f"{image.name} lacks the wave32 descriptor flag")
    preload_length = 0 if wave32 else 10 if target == "gfx90a" else 11
    if (descriptor["arguments"], descriptor["preload_length"], descriptor["preload_offset"]) != (176, preload_length, 0):
        raise ValueError(f"{image.name} has an unexpected {target} kernel descriptor")
    if cdna_tile:
        rows, columns = geometry["macro_tile"]
        block_bytes = geometry.get("depth_u", 32) * 2
        a_bytes, b_bytes = rows * block_bytes, columns * block_bytes
        align = lambda size: (size + 127) // 128 * 128
        banks = prefetch + 1 if lds_copy in ("direct128", "interleaved128") else 2

        def allocation(a_padding, b_padding):
            a_padded = a_bytes + (a_bytes // 128) * a_padding
            b_padded = b_bytes + (b_bytes // 256) * b_padding
            bank_bytes = 1 << (align(a_padded) + align(b_padded) - 1).bit_length()
            return (banks - 1) * bank_bytes + align(a_padded) + b_padded

        expected_lds = allocation(0, 0) if lds_copy else allocation(8, lds_b_padding)
        if target == "gfx942" and geometry in K0_GFX942_DEEP_TILES and expected_lds > 65536:
            expected_lds = allocation(0, 0)
    elif lds_copy in CDNA_LDS_COPY:
        expected_lds = 4096 * (prefetch + 1 if lds_copy == "direct32" else 2)
    else:
        b_fragments = geometry["macro_tile"][1] // 32 if target == "gfx1250" and geometry else 1
        expected_lds = (gfx1250_lds_bytes(staging, b_fragments=b_fragments) if target == "gfx1250" else 0 if wave32
                        else 8192 if lds_layout == "compact" else 12672)
    if descriptor["lds"] != expected_lds:
        raise ValueError(f"{image.name} has an unexpected LDS size for {lds_layout} layout")
    symbol = actual["kernel"]["name"]
    exports = info.partition("DynamicSymbols [")[2].partition("\n]")[0]
    if any(f"Name: {entry} (" not in exports for entry in (symbol, symbol + ".kd")):
        raise ValueError(f"{image.name} is missing its kernel or descriptor export")
    return descriptor


def publish_image(command, llvm, target, artifacts, *, generator_options=()):
    assembly, obj, image = artifacts
    start = perf_counter_ns()
    checked(*command, "--output", assembly, *generator_options)
    generated = perf_counter_ns()
    checked(llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", f"-mcpu={target}",
            "-filetype=obj", assembly, "-o", obj)
    assembled = perf_counter_ns()
    checked(llvm / "ld.lld", "-shared", "--no-undefined", obj, "-o", image)
    linked = perf_counter_ns()
    return tuple((end - begin) / 1e6 for begin, end in
                 ((start, generated), (generated, assembled), (assembled, linked), (start, linked)))


def measure_generation(command, llvm, target, artifacts, hashes, rounds, *, generator_options=()):
    labels = ("generate", "assemble", "link", "code_object")
    with TemporaryDirectory(prefix="tensilelite-generation-") as directory:
        outputs = tuple(Path(directory) / path.name for path in artifacts)
        samples = []
        for trial in range(-1, rounds):
            times = publish_image(command, llvm, target, outputs, generator_options=generator_options)
            if tuple(digest(path) for path in outputs) != hashes:
                raise ValueError(f"Timed generation changed assembly, ELF or HSACO for {artifacts[-1].stem}")
            for path in outputs:
                path.unlink()
            if trial >= 0:
                samples.append(dict(zip(labels, times, strict=True)))
    return {"rounds": rounds, "samples_ms": samples,
            "median_ms": {stage: statistics.median(row[stage] for row in samples) for stage in labels}}


def build(args):
    source_commit, source_dirty = source_metadata(args.source_commit)
    staging = tuple(dict.fromkeys(args.staging or DEFAULT_STAGING))
    prefetches = tuple(dict.fromkeys(args.prefetch or ((0, 1, 2) if args.matrix else (2,))))
    lto_modes = tuple(dict.fromkeys(args.lto or (("on", "off") if args.matrix else ("on",))))
    backend_levels = tuple(dict.fromkeys(args.backend_opt or (2,)))
    schedulers = tuple(dict.fromkeys(args.scheduler or ("default",)))
    legacy = (args.target == TARGET and staging == DEFAULT_STAGING and prefetches == (2,)
              and lto_modes == ("on",) and backend_levels == (2,) and schedulers == ("default",)
              and not args.compare_early_publish and not args.compare_wide_k_tail
              and not args.compare_compact_lds and not args.lds_copy)
    named_backend = backend_levels != (2,)
    named_scheduler = schedulers != ("default",)
    llvm = args.llvm_bin or args.rocm / "lib/llvm/bin"
    config = args.llvm_config or llvm / "llvm-config"
    toolchain = build_toolchain(args, llvm, config, device_clang="on" in lto_modes)
    version = toolchain["tools"]["llvm_config"]["version"]
    reference = metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
    args.output.mkdir(parents=True)
    template = BENCH / "k0-prefetch2.yaml"
    requests = {}
    manifest = {"target": args.target, "source_commit": source_commit, "source_dirty": source_dirty}
    if legacy:
        manifest.update(prefetch=2, llvm=version, request_sha256=digest(template))
        requests[2] = template
    else:
        manifest.update(llvm=version, requests={})
        template_contents = template.read_text()
        for prefetch in prefetches:
            request = args.output / f"k0-prefetch{prefetch}.yaml"
            contents, replacements = re.subn(r"(?m)^  PrefetchGlobalRead: 2$",
                                               f"  PrefetchGlobalRead: {prefetch}", template_contents)
            if replacements != 1:
                raise ValueError(f"Missing the prefetch setting in {template}")
            request.write_text(contents)
            requests[prefetch] = request
            manifest["requests"][str(prefetch)] = {"file": request.name, "sha256": digest(request)}
    manifest.update(symbol=reference["kernel"]["name"], toolchain=toolchain, profiles={})
    geometries = []
    cdna_copies = [None]
    if args.target in ("gfx90a", "gfx942"):
        cdna_copies.extend(dict.fromkeys(args.lds_copy or ()))
    if (args.include_multifragment or args.include_32x64 or args.include_32x64_256
            or args.include_32x64_mfma32 or args.include_large_tiles or args.include_256_tiles):
        manifest["geometry_schema"] = 1
    if args.include_gfx1250_wave_fragments:
        manifest["geometry_schema"] = 1
        geometries.extend((shape, geometry, None, None, None, None)
                          for shape, geometry in GFX1250_K0_WAVE_TILES.items())
    if args.include_32x64 or args.include_32x64_256 or args.include_32x64_mfma32:
        geometries.append(("32x64", K0_WIDE_TILE, None, None, None, None))
    if args.include_32x64_256 or args.include_32x64_mfma32:
        geometries.append(("32x64-256", K0_WIDE_TILE_256, None, None, None, None))
    if args.include_32x64_mfma32 or args.include_multifragment or args.include_large_tiles:
        padding_values = [None, *(padding for padding in dict.fromkeys(args.lds_b_padding or ())
                                  if padding != K0_WIDE_TILE_B_PADDING)]
        tail_strategies = [None, *dict.fromkeys(args.lds_tail or ())]
        b_reads = (None, args.lds_b_read) if args.lds_b_read else (None,)
        shapes = {}
        if args.include_32x64_mfma32:
            shapes["32x64-256-mfma32"] = K0_WIDE_TILE_256
        if args.include_multifragment:
            shapes.update(K0_MULTIFRAGMENT_TILES)
        if args.include_large_tiles:
            shapes.update(K0_LARGE_TILES)
        geometries.extend((shape, geometry, padding, tail, b_read, None)
                          for (shape, geometry), padding, tail, b_read
                          in itertools.product(shapes.items(), padding_values, tail_strategies, b_reads))
        compact_shapes = {}
        if args.include_multifragment:
            compact_shapes["64x64-256-mfma32"] = K0_MULTIFRAGMENT_TILES["64x64-256-mfma32"]
        if args.include_large_tiles:
            compact_shapes["128x128-512-mfma32"] = K0_LARGE_TILES["128x128-512-mfma32"]
        compact_tails = (None, "separate") if "separate" in tail_strategies else (None,)
        geometries.extend((shape, geometry, None, tail, b_read, copy)
                          for (shape, geometry), copy, b_read, tail in itertools.product(
                              compact_shapes.items(), dict.fromkeys(args.lds_copy or ()), b_reads, compact_tails))
    if args.include_256_tiles:
        compact_tails = (None, "separate") if "separate" in (args.lds_tail or ()) else (None,)
        geometries.extend((shape, geometry, None, tail, "transpose", "direct128")
                          for (shape, geometry), tail in itertools.product(
                              K0_DIRECT_LARGE_TILES.items(), compact_tails))

    b_xor_shifts = [None, *dict.fromkeys(args.lds_b_xor_shift or ())]
    placements = ["default"]
    if args.compare_early_publish:
        placements.append("early")
    if args.compare_alternating:
        placements.append("alternating")
    if args.compare_wide_k_tail:
        placements.append("wide-k-tail")
    if args.compare_separate_k_tail:
        placements.append("separate-k-tail")
    publish_modes = ("early", "alternating")
    layouts = ("padded", "compact") if args.compare_compact_lds else ("padded",)
    masks = (False, True) if args.compare_masked_a else (False,)
    for mode, lto, backend, placement, layout, masked_a in itertools.product(
            staging, lto_modes, backend_levels, placements, layouts, masks):
        if mode != "wide" and placement != "default":
            continue
        tree_name = mode if lto == "on" else f"{mode}-lto-off"
        if backend != 2:
            tree_name += f"-backend-o{backend}"
        if placement in publish_modes:
            tree_name += f"-{placement}-publish"
        elif placement == "wide-k-tail":
            tree_name += "-wide-k-tail"
        if layout == "compact":
            tree_name += "-compact-lds"
        if masked_a:
            tree_name += "-masked-a"
        tree = (args.build_dir or args.output / "build") / tree_name
        device_clang = [f"-DTL_LLVM_DEVICE_CLANG={llvm / 'clang++'}"] if lto == "on" else []
        checked("cmake", "-S", SOURCE, "-B", tree,
                "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_CXX_COMPILER={args.compiler}",
                "-DTL_ENABLE_LLVM_ORDINARY=ON", "-DTL_ENABLE_LLVM_LDS_PILOT=ON",
                f"-DTL_ENABLE_LLVM_LTO={lto.upper()}", f"-DTL_LLVM_CONFIG={config}", *device_clang,
                f"-DTL_LLVM_BACKEND_OPT_LEVEL={backend}",
                f"-DTL_LLVM_K0_EARLY_LDS_PUBLISH={'ON' if placement in publish_modes else 'OFF'}",
                f"-DTL_LLVM_K0_COMPACT_LDS={'ON' if layout == 'compact' else 'OFF'}",
                f"-DTL_LLVM_K0_WIDE_K_TAIL={'ON' if placement == 'wide-k-tail' else 'OFF'}",
                f"-DTL_LLVM_K0_ALTERNATE_LOAD_REGISTERS={'ON' if placement == 'alternating' else 'OFF'}",
                f"-DTL_ENABLE_LLVM_K0_WIDE_STAGING={'ON' if mode in WIDE_OPERAND else 'OFF'}",
                f"-DTL_LLVM_K0_WIDE_OPERAND={WIDE_OPERAND.get(mode, 'both')}",
                f"-DTL_LLVM_GFX1250_MASKED_A={'ON' if masked_a else 'OFF'}",
                f"-DTL_LLVM_GFX1250_K0_TRANSPOSE_B={'ON' if mode == 'wide-transpose' else 'OFF'}",
                f"-DTL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B={'ON' if mode == 'wide-lds-transpose' else 'OFF'}")
        checked("cmake", "--build", tree, "--target", "generator-llvm-ordinary", "--parallel", str(args.jobs))
        generator = tree / "generator-llvm-ordinary"
        generator_hash = digest(generator)
        for (prefetch, request), scheduler, copy32 in itertools.product(requests.items(), schedulers, cdna_copies):
            if (placement in publish_modes and prefetch != 2
                    or placement in ("wide-k-tail", "separate-k-tail") and prefetch != 1):
                continue
            name = mode if legacy else f"{mode}-p{prefetch}-lto-{lto}"
            if named_backend:
                name += f"-backend-o{backend}"
            if named_scheduler:
                name += f"-sched-{scheduler}"
            if placement in publish_modes:
                name += f"-{placement}-publish"
            elif placement in ("wide-k-tail", "separate-k-tail"):
                name += f"-{placement}"
            if layout == "compact":
                name += "-compact-lds"
            if copy32:
                name += f"-lds-{copy32}"
            if masked_a:
                name += "-masked-a"
            assembly, obj, image = (args.output / f"{name}.{ext}" for ext in ("s", "o", "hsaco"))
            command = [generator, "--emit-k0-yaml", request, "--target", args.target]
            generator_options = ("--lds-copy", copy32) if copy32 else ("--scheduler", scheduler)
            if placement == "separate-k-tail":
                generator_options = ("--lds-tail", "separate")
            artifacts = (assembly, obj, image)
            publish_image(command, llvm, args.target, artifacts, generator_options=generator_options)
            instructions = assembly.read_text()
            if copy32:
                direct = re.search(r"(?m)^\s*(?:global_load_dword[^\n]* lds|global_load_lds_dword )", instructions)
                if bool(direct) != (copy32 == "direct32"):
                    raise ValueError(f"{name} did not emit the selected 32-bit LDS transfer")
            elif args.target == "gfx1250":
                verify_gfx1250_staging(instructions, mode, prefetch)
            else:
                wide_store = re.search(r"(?m)^\s*ds_write(?:2(?:st64)?)?_b64\s|^\s*ds_write_b128\s",
                                       instructions)
                if bool(wide_store) != (mode in WIDE_OPERAND):
                    raise ValueError(f"{name} has an unexpected LDS staging width")
            schedule_diagnostic = None
            if placement in publish_modes:
                try:
                    verify_early_publish(instructions, alternating=placement == "alternating")
                except ValueError as error:
                    if not args.keep_observed_schedules:
                        manifest.setdefault("rejected_profiles", {})[name] = str(error)
                        print(f"Excluded {name}: {error}", file=sys.stderr, flush=True)
                        continue
                    schedule_diagnostic = str(error)
                    print(f"Checking observed schedule for {name}: {error}", file=sys.stderr, flush=True)
            descriptor = inspect_image(llvm, image, reference, args.target, lds_layout=layout,
                                       staging=mode, lds_copy=copy32, prefetch=prefetch)
            hashes = tuple(digest(path) for path in artifacts)
            profile = {"file": image.name, "sha256": hashes[2], "assembly_sha256": hashes[0],
                       "object_sha256": hashes[1], "generator_sha256": generator_hash}
            if copy32:
                profile.update(lds_copy=copy32, lds_bytes=descriptor["lds"])
            if args.compare_compact_lds:
                profile.update(lds_layout=layout, lds_bytes=descriptor["lds"])
            if args.target == "gfx1250":
                profile["lds_bytes"] = descriptor["lds"]
            if args.generation_rounds:
                profile["generation"] = measure_generation(command, llvm, args.target, artifacts, hashes,
                                                           args.generation_rounds, generator_options=generator_options)
            if not legacy:
                profile.update(staging=mode, prefetch=prefetch, lto=lto, backend_opt=backend)
                if masked_a:
                    profile["masked_a"] = True
            if named_scheduler:
                profile["scheduler"] = scheduler
            if args.compare_early_publish:
                profile["lds_publish"] = placement if placement in publish_modes else "default"
                if args.keep_observed_schedules:
                    if schedule_diagnostic is not None:
                        profile.update(schedule_status="observed", schedule_diagnostic=schedule_diagnostic)
                    else:
                        profile["schedule_status"] = "intended" if placement in publish_modes else "control"
            if args.compare_wide_k_tail or args.compare_separate_k_tail:
                profile["k_tail"] = {"wide-k-tail": "wide-blocks", "separate-k-tail": "separate"}.get(placement, "default")
            if geometries:
                profile["geometry"] = (GFX1250_K0_TILE if args.target == "gfx1250"
                                       else {"macro_tile": [32, 32], "threads": 256})
            manifest["profiles"][name] = profile
            for (shape, geometry, padding, tail, b_read, copy), shift in itertools.product(geometries, b_xor_shifts):
                if shift is not None and not shape.endswith("-mfma32"):
                    continue
                if prefetch == 0 and (copy == "interleaved128" or args.target == "gfx1250"):
                    continue
                wide_name = f"{name}-{shape}"
                wide_options = []
                if padding is not None:
                    wide_name += f"-padb{padding}"
                    wide_options.extend(("--lds-b-padding", str(padding)))
                if tail is not None:
                    wide_name += f"-tail-{tail}"
                    wide_options.extend(("--lds-tail", tail))
                if b_read is not None:
                    wide_name += f"-b-read-{b_read}"
                    wide_options.extend(("--lds-b-read", b_read))
                if shift is not None:
                    wide_name += f"-xor-b{shift}"
                    wide_options.extend(("--lds-b-xor-shift", str(shift)))
                if copy is not None:
                    wide_name += f"-lds-{copy}"
                    wide_options.extend(("--lds-copy", copy))
                outputs = tuple(args.output / f"{wide_name}.{suffix}" for suffix in ("s", "o", "hsaco"))
                wide_command = [generator, "--emit-config", f"k0-{shape}", "--target", args.target]
                if shape.endswith("-wmma32") or (shape.endswith("-mfma32") and prefetch != 2):
                    wide_options.extend(("--prefetch", str(prefetch)))
                if not shape.endswith(("-mfma32", "-wmma32")) and prefetch != 2:
                    continue
                publish_image(wide_command, llvm, args.target, outputs, generator_options=wide_options)
                if shape.endswith("-wmma32"):
                    m, n = geometry["macro_tile"]
                    verify_gfx1250_staging(outputs[0].read_text(), mode, prefetch, a_fragments=m // 32, b_fragments=n // 32)
                if shape.endswith("-mfma32"):
                    instructions = outputs[0].read_text()
                    if ("v_mfma_f32_16x16x32_f16 " not in instructions
                            or "v_mfma_f32_16x16x16f16 " in instructions):
                        raise ValueError(f"{wide_name} requires 32-element MFMA reduction")
                    if ("ds_read_b64_tr_b16 " in instructions) != (b_read == "transpose"):
                        raise ValueError(f"{wide_name} does not match the requested B LDS read method")
                    if ("global_load_lds_dwordx4 " in instructions) != (copy in ("direct128", "interleaved128")):
                        raise ValueError(f"{wide_name} does not match the requested LDS copy method")
                wide_descriptor = inspect_image(
                    llvm, outputs[2], reference, args.target, geometry=geometry, staging=mode,
                    lds_b_padding=K0_WIDE_TILE_B_PADDING if padding is None else padding, lds_copy=copy, prefetch=prefetch)
                wide_hashes = tuple(digest(file) for file in outputs)
                wide_profile = dict(profile, file=outputs[2].name, sha256=wide_hashes[2],
                                    assembly_sha256=wide_hashes[0], object_sha256=wide_hashes[1],
                                    geometry=geometry, lds_bytes=wide_descriptor["lds"])
                if padding is not None:
                    wide_profile["lds_b_padding_bytes"] = padding
                if tail is not None:
                    wide_profile["lds_tail"] = tail
                if b_read is not None:
                    wide_profile["lds_b_read"] = b_read
                if shift is not None:
                    wide_profile["lds_b_xor_shift"] = shift
                if copy is not None:
                    wide_profile["lds_copy"] = copy
                if args.generation_rounds:
                    wide_profile["generation"] = measure_generation(
                        wide_command, llvm, args.target, outputs, wide_hashes, args.generation_rounds,
                        generator_options=wide_options)
                manifest["profiles"][wide_name] = wide_profile
    if not legacy:
        names = manifest["profiles"]
        default = "scalar-p2-lto-on-backend-o2" if named_backend else "scalar-p2-lto-on"
        if named_scheduler:
            default += "-sched-default"
        if args.compare_early_publish and not named_backend and not named_scheduler:
            default = "wide-p2-lto-on"
        if args.compare_wide_k_tail and not args.compare_early_publish and not named_backend and not named_scheduler:
            default = "wide-p1-lto-on"
        manifest["baseline"] = default if default in names else next(iter(names))
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Built and checked {len(manifest['profiles'])} {args.target} code objects in {args.output}")


def distribution(values):
    lower, upper = statistics.quantiles(values, n=4, method="inclusive")[::2]
    return {"median": statistics.median(values), "p25": lower, "p75": upper}


def read_verified(text, image_count, target=TARGET):
    rows = [line.split("\t") for line in text.splitlines()]
    device = [row[1:] for row in rows if row[0] == "device"]
    problem = [row[1:] for row in rows if row[0] == "problem"]
    verified = [row[1:] for row in rows if row[0] == "verified"]
    if (len(device) != 1 or len(device[0]) != 5 or device[0][1].split(":", 1)[0] != target
            or len(problem) != 1 or verified != [[str(image_count)]]):
        raise ValueError(f"Missing {target} device identity, workload, or output verification")
    device_fields = ("name", "target", "compute_units", "driver", "runtime")
    problem_fields = ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "beta",
                      "a_base_offset_bytes", "b_base_offset_bytes", "workgroups")
    return rows, {"device": dict(zip(device_fields, device[0], strict=True)),
                  "problem": dict(zip(problem_fields, problem[0], strict=True))}


def read_samples(text, rounds, profiles, target=TARGET):
    rows, result = read_verified(text, len(profiles), target)
    batch = [row[1:] for row in rows if row[0] == "launches_per_sample"]
    if batch:
        if len(batch) != 1 or len(batch[0]) != 1 or int(batch[0][0]) < 1:
            raise ValueError("Invalid number of launches per timing sample")
        result["launches_per_sample"] = int(batch[0][0])
    samples, positions = {}, set()
    for _, round_number, position, name, gpu, host in (row for row in rows if row[0] == "sample"):
        key = int(round_number), name
        place = int(round_number), int(position)
        times = float(gpu), float(host)
        if key in samples or place in positions or any(not math.isfinite(x) or x < 0 for x in times):
            raise ValueError("Duplicate or invalid timing sample")
        samples[key] = times
        positions.add(place)
    if (set(samples) != {(n, name) for n in range(rounds) for name in profiles}
            or positions != {(n, p) for n in range(rounds) for p in range(len(profiles))}):
        raise ValueError("Expected every profile in every timing round")
    return samples, result


def parse_samples(text, rounds, profiles=PROFILES, baseline="scalar", target=TARGET):
    samples, result = read_samples(text, rounds, profiles, target)
    reference = [samples[n, baseline][0] for n in range(rounds)]
    production = None
    if "hipblaslt" in profiles:
        production = [samples[n, "hipblaslt"][0] for n in range(rounds)]
        result["paired_change_vs_hipblaslt_percent"] = {}
    timings = {}
    for name in profiles:
        gpu, host = zip(*(samples[n, name] for n in range(rounds)))
        timings[name] = {"device_us": distribution(gpu), "launch_and_sync_us": distribution(host),
                         "paired_change_percent": paired_change(gpu, reference)}
        if production is not None and name != "hipblaslt":
            result["paired_change_vs_hipblaslt_percent"][name] = paired_change(gpu, production)
    result["timings"] = timings
    return result


def paired_change(values, reference):
    if not all(values) or not all(reference):
        return None
    return distribution([100 * (x / y - 1) for x, y in zip(values, reference, strict=True)])


def describe(result, comparison="wide", baseline="scalar", repeat="scalar-repeat"):
    timings = result["timings"]
    reference_us, profile_us = (timings[name]["device_us"]["median"] for name in (baseline, comparison))
    change = timings[comparison]["paired_change_percent"]
    control = timings[repeat]["paired_change_percent"]
    if change is None or control is None:
        return f"{reference_us:9.3f} {profile_us:9.3f}       n/a    timer resolution"
    decision = "inconclusive"
    if change["p75"] < min(0, control["p25"]):
        decision = f"{comparison} faster in this run"
    if change["p25"] > max(0, control["p75"]):
        decision = f"{comparison} slower in this run"
    return f"{reference_us:9.3f} {profile_us:9.3f} {change['median']:+8.2f}%    {decision}"


CONVERSION_SYMBOL = "Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1"


def inspect_conversion(llvm, image, target):
    info = subprocess.check_output([llvm / "llvm-readobj", "--file-headers", "--dyn-symbols", "--notes", image],
                                   text=True)
    exports = info.partition("DynamicSymbols [")[2].partition("\n]")[0]
    if (target not in ("gfx90a", "gfx950", "gfx1250") or "SharedObject" not in info
            or f"EF_AMDGPU_MACH_AMDGCN_{target.upper()}" not in info
            or any(f"Name: {symbol} (" not in exports for symbol in
                   (CONVERSION_SYMBOL, CONVERSION_SYMBOL + ".kd"))):
        raise ValueError(f"Expected the linked {target} split-K conversion kernel and descriptor")
    records = re.split(r"(?m)(?=^  - \.)", info.partition("amdhsa.kernels:")[2])
    kernel = [block for block in records if re.search(
        rf"(?m)^    \.name:\s+{CONVERSION_SYMBOL}$", block)]
    if len(kernel) != 1:
        raise ValueError("Expected one conversion metadata record for the required symbol")
    arguments = re.findall(r"\.offset:\s+(\d+)\s+\.size:\s+(\d+)\s+\.value_kind:\s+(\w+)",
                           kernel[0])
    expected = [(str(offset), str(size), "by_value") for offset, size in
                ((0, 104), (104, 4), (108, 4), (112, 8), (120, 8))]
    host = [argument for argument in arguments if int(argument[0]) < 128]
    if host != expected or len(arguments) <= len(host) or arguments[len(host)][0] != "128":
        raise ValueError("Conversion image differs from the pinned 128-byte host argument contract")
    return {"symbol": CONVERSION_SYMBOL, "sha256": digest(image), "host_argument_bytes": 128}


def capture_case(exe, device, symbol, case, modules, log_path, *, target, warmups=0, rounds=0,
                 time_hipblaslt=False, batch_timing=False, hipblaslt_algorithm=None, launcher=(), cpu_only=False,
                 conversion_image=None, launches_per_sample=None):
    reference_args = ["--cpu-only"] if cpu_only else []
    conversion_args = ["--conversion-image", conversion_image] if conversion_image else []
    library_args = [] if hipblaslt_algorithm is None else ["--hipblaslt-algorithm", str(hipblaslt_algorithm)]
    images = {name: item if isinstance(item, tuple) else (item, None) for name, item in modules.items()}
    geometry_args = ["--image-geometry", ",".join(
        f"{name}:{','.join(map(str, geometry['macro_tile']))},{geometry['threads']}"
        for name, (_, geometry) in images.items() if geometry)] if any(
            geometry for _, geometry in images.values()) else []
    module_args = [value for name, (image, _) in images.items() for value in (name, image)]
    if time_hipblaslt:
        module_args.append("--time-hipblaslt")
    if batch_timing:
        module_args.append("--batch-timing")
    if launches_per_sample is not None:
        module_args.append(f"--launches-per-sample={launches_per_sample}")
    with log_path.open("w") as log:
        proc = subprocess.run([*launcher, exe, "--target", target, *reference_args, *conversion_args, *library_args, str(device), str(warmups), str(rounds),
                               case, symbol, *geometry_args, *module_args],
                              cwd=log_path.parent if launcher else None, text=True, stdout=log, stderr=subprocess.PIPE)
    if proc.returncode:
        raise ValueError(proc.stderr.strip() or f"Benchmark exited {proc.returncode}")
    return log_path.read_text()


def read_production(rows):
    receipt = [row[1:] for row in rows if row[0] == "hipblaslt"]
    if len(receipt) != 1 or len(receipt[0]) != 7:
        raise ValueError("Missing the installed hipBLASLt solution from correctness verification")
    version, revision, index, solution, kernel, limit, workspace = receipt[0]
    return {"version": int(version), "revision": revision, "algorithm_index": int(index),
            "solution_name": solution, "kernel_name": kernel, "workspace_limit_bytes": int(limit),
            "workspace_bytes": int(workspace)}


def verify_all(args, exe, symbol, modules, cases, manifest_hash, host_toolchain, *,
               target, launcher=(), hipblaslt_algorithms=None, cpu_only=False, conversion_image=None):
    report = {"manifest_sha256": manifest_hash, "host_toolchain": host_toolchain, "verified": {}, "failures": {}}
    if cpu_only:
        report["reference"] = "cpu"
    if conversion_image:
        report["conversion"] = inspect_conversion(args.rocm / "lib/llvm/bin", conversion_image, target)
    profiles = "scalar and wide" if tuple(modules) == DEFAULT_STAGING else f"all {len(modules)} profiles"
    for case in cases:
        try:
            text = capture_case(exe, args.device, symbol, case, modules, args.output / f"{case}.check.tsv",
                                target=target, launcher=launcher, cpu_only=cpu_only, conversion_image=conversion_image,
                                hipblaslt_algorithm=(hipblaslt_algorithms or {}).get(case))
            rows, data = read_verified(text, len(modules), target)
            if conversion_image:
                conversions = [row[1:] for row in rows if row[0] == "conversion-verified"]
                if conversions != [[name, CONVERSION_SYMBOL] for name in modules]:
                    raise ValueError("Missing per-image GPU conversion verification")
                data["conversion_verified"] = list(modules)
            if any(row[0] in ("sample", "launches_per_sample") for row in rows):
                raise ValueError("Unexpected timing data during correctness checks")
            if cpu_only:
                if any(row[0] == "hipblaslt" for row in rows):
                    raise ValueError("Unexpected hipBLASLt solution during CPU-only verification")
                print(f"{case:18s} {profiles} match CPU", flush=True)
            else:
                data["hipblaslt"] = read_production(rows)
                index = data["hipblaslt"]["algorithm_index"]
                print(f"{case:18s} {profiles} match hipBLASLt (algo {index}) and CPU", flush=True)
            report["verified"][case] = data
        except ValueError as error:
            report["failures"][case] = str(error)
            print(f"{case:18s} fail  {error}", file=sys.stderr, flush=True)
            break
    if conversion_image and digest(conversion_image) != report["conversion"]["sha256"]:
        raise ValueError("Conversion image changed during verification")
    (args.output / "verification.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def library_directory(rocm, name):
    for part in ("lib", "lib64"):
        directory = rocm / part
        if (directory / f"lib{name}.so").is_file():
            return directory
    raise ValueError(f"Missing lib{name}.so under {rocm}. Use the installed ROCm development libraries.")


def write_generation_comparison(path, profiles, results):
    timed = [name for name, profile in profiles.items() if "generation" in profile]
    if not timed:
        return
    with path.open("w") as stream:
        table = csv.writer(stream, delimiter="\t", lineterminator="\n")
        table.writerow(("target", "device", "workload", "profile", "hsaco_sha256", "lds_bytes",
                        "generate_ms", "assemble_ms",
                        "link_ms", "code_object_ms", "gpu_us", "paired_percent_vs_baseline",
                        "hipblaslt_gpu_us", "paired_percent_vs_hipblaslt"))
        for case, result in results.items():
            device = result["device"]
            timings = result["timings"]
            production = timings.get("hipblaslt", {})
            for name in timed:
                profile = profiles[name]
                cost = profile["generation"]["median_ms"]
                timing = timings[name]
                baseline = timing["paired_change_percent"] or {}
                installed = result.get("paired_change_vs_hipblaslt_percent", {}).get(name) or {}
                table.writerow((device["target"], device["name"], case, name, profile["sha256"],
                                profile.get("lds_bytes"), *(f"{cost[stage]:.3f}" for stage in
                                ("generate", "assemble", "link", "code_object")),
                                timing["device_us"]["median"], baseline.get("median"),
                                production.get("device_us", {}).get("median"), installed.get("median")))


def select_profiles(profiles, selected, baseline):
    names = dict.fromkeys(selected or profiles)
    unknown = names.keys() - profiles.keys()
    if unknown:
        raise ValueError(f"Unknown profiles {', '.join(sorted(unknown))}. Available profiles: {', '.join(profiles)}")
    if baseline not in names:
        raise ValueError(f"Baseline {baseline!r} must be among the selected profiles: {', '.join(names)}")
    return {name: profiles[name] for name in names}


def run_benchmark(args):
    manifest = json.loads(args.manifest.read_text())
    profiles = manifest.get("profiles", {})
    target = manifest.get("target")
    legacy = "baseline" not in manifest
    if (target not in TARGETS or not profiles
            or set(profiles).intersection(("scalar-repeat", "baseline-repeat", "hipblaslt"))
            or (legacy and (target != TARGET or manifest.get("prefetch") != 2 or set(profiles) != set(DEFAULT_STAGING)))):
        raise ValueError("Expected a K0 benchmark manifest from the build command")
    baseline = getattr(args, "baseline", None) or manifest.get("baseline", "scalar")
    profiles = select_profiles(profiles, getattr(args, "profile", None), baseline)
    runner_commit, runner_dirty = source_metadata(args.source_commit) if args.action == "run" else (None, None)
    modules = {}
    schema = manifest.get("geometry_schema")
    if schema is not None and (schema != 1 or target not in ("gfx950", "gfx1250")):
        raise ValueError("Unsupported geometry schema or target")
    validate_resources = schema or any("lds_copy" in item for item in profiles.values())
    reference = metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text()) if validate_resources else None
    for name, item in profiles.items():
        image = args.manifest.parent / item["file"]
        if digest(image) != item["sha256"]:
            raise ValueError(f"Code-object hash mismatch for {name}")
        geometry = item.get("geometry")
        if "masked_a" in item and (target != "gfx1250" or item["masked_a"] is not True):
            raise ValueError(f"Invalid masked A profile {name}")
        shift = item.get("lds_b_xor_shift")
        if "lds_b_xor_shift" in item and (
            schema != 1 or target != "gfx950" or type(shift) is not int or shift not in range(5)
            or geometry not in (K0_WIDE_TILE_256, *K0_MULTIFRAGMENT_TILES.values(),
                                 *K0_LARGE_TILES.values(), *K0_DIRECT_LARGE_TILES.values())
        ):
            raise ValueError(f"Unsupported LDS B permutation for {name}")
        if schema and target == "gfx1250":
            stage = item.get("staging")
            if (geometry not in (GFX1250_K0_TILE, *GFX1250_K0_WAVE_TILES.values())
                    or stage not in ("scalar", *WIDE_OPERAND)
                    or (geometry in GFX1250_K0_WAVE_TILES.values() and item.get("prefetch") not in (1, 2))):
                raise ValueError(f"Unsupported gfx1250 staging or geometry for {name}")
            inspect_image(args.rocm / "lib/llvm/bin", image, reference, target, geometry=geometry, staging=stage)
        elif schema:
            if geometry not in ({"macro_tile": [32, 32], "threads": 256}, *K0_WIDE_TILES):
                raise ValueError(f"Unsupported or missing geometry for {name}")
            padding = item.get("lds_b_padding_bytes", K0_WIDE_TILE_B_PADDING)
            if (type(padding) is not int or padding not in K0_WIDE_TILE_PADDING_SWEEP
                    or ("lds_b_padding_bytes" in item and geometry not in (K0_WIDE_TILE_256, *K0_MULTIFRAGMENT_TILES.values(), *K0_LARGE_TILES.values()))):
                raise ValueError(f"Unsupported LDS B padding for {name}")
            copy = item.get("lds_copy")
            prefetch = item.get("prefetch")
            if copy is not None and (copy not in GFX950_LDS_COPY or prefetch not in (0, 1, 2)
                    or (geometry not in (K0_MULTIFRAGMENT_TILES["64x64-256-mfma32"],
                                         K0_LARGE_TILES["128x128-512-mfma32"])
                        and not (geometry in K0_DIRECT_LARGE_TILES.values() and copy == "direct128"))
                    or "lds_b_padding_bytes" in item):
                raise ValueError(f"Unsupported LDS copy for {name}")
            inspect_image(args.rocm / "lib/llvm/bin", image, reference, target, geometry=geometry,
                          lds_b_padding=padding, lds_copy=copy, prefetch=prefetch)
        elif "lds_copy" in item:
            if (target not in ("gfx90a", "gfx942") or item["lds_copy"] not in CDNA_LDS_COPY
                    or item.get("prefetch") not in (0, 1, 2) or geometry is not None
                    or "lds_b_padding_bytes" in item):
                raise ValueError(f"Unsupported K0 32-bit LDS profile {name}")
            inspect_image(args.rocm / "lib/llvm/bin", image, reference, target,
                          lds_copy=item["lds_copy"], prefetch=item["prefetch"])
        elif geometry is not None or "lds_b_padding_bytes" in item:
            raise ValueError(f"Geometry schema missing for {name}")
        modules[name] = (image, geometry if geometry in (*K0_WIDE_TILES, *GFX1250_K0_WAVE_TILES.values()) else None)
    link = []
    for library in dict.fromkeys(library_directory(args.rocm, name) for name in ("hipblaslt", "amdhip64")):
        link.extend(("-L", library, f"-Wl,-rpath,{library}"))
    args.output.mkdir(parents=True)
    exe = args.output / "k0-bench"
    host_toolchain = {"compiler": tool_version(args.compiler), "rocm": str(args.rocm)}
    checked(args.compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
            "-D__HIP_PLATFORM_AMD__", "-isystem", args.rocm / "include", BENCH / "k0-bench.cpp",
            *link, "-lhipblaslt", "-lamdhip64", "-o", exe)
    pointer_array = getattr(args, "pointer_array", False)
    list_mode = "--list-pointer-array" if pointer_array else "--list"
    if getattr(args, "prefetch_fixtures", False):
        list_mode = "--list-prefetch"
    if getattr(args, "split_workspace", False):
        list_mode = "--list-split-workspace"
    if getattr(args, "direct_epilogue", False):
        list_mode = "--list-direct-epilogue"
    supported = subprocess.check_output([exe, list_mode], text=True).splitlines()
    if not supported:
        raise ValueError("The GPU runner listed no workloads")
    cases = supported if args.action == "verify" else list(dict.fromkeys(args.case or supported))
    available = set(supported)
    if target == "gfx950" and list_mode == "--list":
        available.add("aligned-k-tail")
    if target == "gfx90a" and list_mode == "--list":
        available.update(("k-tail-odd-a-stride", "k-tail-odd-b-stride"))
    if unknown := set(cases) - available:
        raise ValueError(f"Unknown workloads {sorted(unknown)}")
    manifest_hash = digest(args.manifest)
    if args.action == "trace":
        launcher = (args.rocm / "bin/rocprofv3", "--kernel-trace", "--output-format", "csv", "json",
                    "--output-directory", args.output / "rocprof", "--")
        report = verify_all(args, exe, manifest["symbol"], modules, cases, manifest_hash, host_toolchain,
                            target=target, launcher=launcher)
        if report["failures"]:
            return True
        if not any((args.output / "rocprof").rglob("*kernel_trace.csv")):
            raise ValueError("ROCprof did not write a kernel dispatch trace")
        return False
    algorithm = getattr(args, "hipblaslt_algorithm", None)
    hipblaslt_algorithms = dict.fromkeys(cases, algorithm) if algorithm is not None else {}
    proof_cases = list(dict.fromkeys((*supported, *cases)))
    verification = verify_all(args, exe, manifest["symbol"], modules, proof_cases, manifest_hash, host_toolchain,
                              target=target, hipblaslt_algorithms=hipblaslt_algorithms,
                              cpu_only=getattr(args, "cpu_only", False),
                              conversion_image=getattr(args, "conversion_image", None))
    if verification["failures"]:
        return True
    if args.action == "verify":
        return False

    time_hipblaslt = args.time_hipblaslt
    legacy_timing = legacy and baseline == "scalar" and not time_hipblaslt
    repeat = "scalar-repeat" if legacy_timing else "baseline-repeat"
    modules[repeat] = modules[baseline]
    results = {"manifest_sha256": manifest_hash, "rounds": args.rounds, "warmups": args.warmups,
               "source_commit": manifest.get("source_commit"), "source_dirty": manifest.get("source_dirty"),
               "runner_source_commit": runner_commit, "runner_source_dirty": runner_dirty,
               "host_toolchain": host_toolchain, "results": {}, "failures": {}}
    if not legacy_timing:
        results.update(baseline=baseline, same_image_control=repeat)
    timing_profiles = tuple(modules)
    if time_hipblaslt:
        results.update(production_profile="hipblaslt", timing_mode="stream-events")
        timing_profiles += ("hipblaslt",)
    if args.batch_timing:
        results["timing_mode"] = "batched-stream-events"
    for case in cases:
        try:
            text = capture_case(exe, args.device, manifest["symbol"], case, modules, args.output / f"{case}.tsv",
                                target=target, warmups=args.warmups, rounds=args.rounds, time_hipblaslt=time_hipblaslt,
                                batch_timing=args.batch_timing, hipblaslt_algorithm=algorithm,
                                cpu_only=args.cpu_only, launches_per_sample=args.launches_per_sample)
            result = parse_samples(text, args.rounds, timing_profiles, baseline, target)
            if args.batch_timing and "launches_per_sample" not in result:
                raise ValueError("Missing launch count for batched timing")
            if args.launches_per_sample is not None and result["launches_per_sample"] != args.launches_per_sample:
                raise ValueError("Reported launch count differs from --launches-per-sample")
            proven = verification["verified"][case]
            if result["device"] != proven["device"] or result["problem"] != proven["problem"]:
                raise ValueError("Timed device or workload differs from the correctness comparison")
            if time_hipblaslt:
                receipt = read_production([line.split("\t") for line in text.splitlines()])
                if receipt != proven["hipblaslt"]:
                    raise ValueError("Timed hipBLASLt solution differs from the correctness comparison")
                result["hipblaslt"] = receipt
            results["results"][case] = result
        except ValueError as error:
            results["failures"][case] = str(error)
            print(f"{case:18s} fail  {error}", file=sys.stderr, flush=True)
        (args.output / "results.json").write_text(json.dumps(results, indent=2) + "\n")
        if results["failures"]:
            return True
    write_generation_comparison(args.output / "generation-vs-gpu.tsv", profiles, results["results"])
    if legacy_timing:
        print(f"{'workload':18s} {'check':5s} {'scalar us':>9s} {'wide us':>9s} {'paired %':>9s}    signal", flush=True)
        for case, result in results["results"].items():
            print(f"{case:18s} pass  {describe(result)}", flush=True)
    else:
        print(f"Timing baseline {baseline}", flush=True)
        label_width = max(map(len, timing_profiles))
        print(f"{'workload':18s} {'profile':{label_width}s} {'base us':>9s} {'device us':>9s} {'paired %':>9s}    signal", flush=True)
        for case, result in results["results"].items():
            for name in timing_profiles:
                if name == repeat:
                    continue
                if name == baseline:
                    time = result["timings"][name]["device_us"]["median"]
                    summary = f"{time:9.3f} {time:9.3f}        --    baseline"
                else:
                    summary = describe(result, name, baseline, repeat)
                print(f"{case:18s} {name:{label_width}s} {summary}", flush=True)
    return False


def path(value):
    return Path(value).expanduser().resolve()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    prepare = commands.add_parser("build", help="compile ahead-of-time variants and verify their ELF")
    verify = commands.add_parser("verify", help="check LLVM outputs against the installed hipBLASLt and CPU")
    benchmark = commands.add_parser("run", help="verify the workload suite before any GPU timing")
    trace = commands.add_parser("trace", help="capture GPU kernel dispatches while checking one workload")
    for command in (prepare, verify, benchmark, trace):
        command.add_argument("--rocm", type=path, default=path(os.environ.get("ROCM_PATH", "/opt/rocm")))
        command.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
        command.add_argument("--output", type=path, required=True)
    prepare.add_argument("--target", choices=TARGETS, default=TARGET)
    prepare.add_argument("--llvm-bin", type=path)
    prepare.add_argument("--llvm-config", type=path)
    prepare.add_argument("--build-dir", type=path)
    prepare.add_argument("--jobs", type=int, default=4)
    prepare.add_argument("--generation-rounds", type=int, default=0,
                         help="record per-profile CPU generation, assembly and link wall times")
    for command in (prepare, benchmark):
        command.add_argument("--source-commit", type=commit_id,
                             help="full Git commit ID (required for staged source archives)")
    prepare.add_argument("--include-32x64", action="store_true", help="include the gfx950 32x64 geometry diagnostic")
    prepare.add_argument("--include-32x64-256", action="store_true",
                         help="include both gfx950 32x64 workgroup sizes")
    prepare.add_argument("--lds-copy", choices=(*CDNA_LDS_COPY, *GFX950_LDS_COPY), action="append",
                         help="add compact LDS transfer variants for the selected target")
    prepare.add_argument("--include-large-tiles", action="store_true",
                         help="include gfx950 128x64, 64x128 and 128x128 MFMA32 tiles with 512 work-items")
    prepare.add_argument("--include-256-tiles", action="store_true",
                         help="include gfx950 256x128 and 256x256 compact direct LDS experiments")
    prepare.add_argument("--include-multifragment", action="store_true",
                         help="include gfx950 64x32 and 64x64 MFMA32 tiles with 256 work-items")
    prepare.add_argument("--include-32x64-mfma32", action="store_true",
                         help="include both gfx950 32x64 workgroup sizes and the wider MFMA variant")
    prepare.add_argument("--lds-b-padding", type=int, choices=K0_WIDE_TILE_PADDING_SWEEP, action="append",
                         help="add a wide-MFMA image with this LDS B padding in bytes (repeatable)")
    prepare.add_argument("--lds-b-xor-shift", type=int, choices=range(5), action="append",
                         help="XOR the LDS column group with shifted K-row bits (repeatable)")
    prepare.add_argument("--lds-tail", choices=("guarded", "separate"), action="append",
                         help="add an MFMA32 staging strategy for a short K tail (repeatable)")
    prepare.add_argument("--lds-b-read", choices=("transpose",),
                         help="add MFMA32 profiles that use gfx950 transposing LDS reads for B")
    prepare.add_argument("--include-gfx1250-wave-fragments", action="store_true",
                         help="add gfx1250 64x32, 32x64 and 64x64 K0 wave-fragment tiles at PGR1 or PGR2")
    prepare.add_argument("--matrix", action="store_true", help="build every prefetch and LTO combination")
    prepare.add_argument("--staging", choices=("scalar", *WIDE_OPERAND), action="append",
                         help="select a staging profile (repeatable, default: scalar and wide)")
    prepare.add_argument("--prefetch", type=int, choices=(0, 1, 2), action="append",
                         help="select PrefetchGlobalRead for the K0 YAML (repeatable, default: 2)")
    prepare.add_argument("--lto", choices=("on", "off"), action="append",
                         help="select device LTO (repeatable, default: on)")
    prepare.add_argument("--backend-opt", type=int, choices=(1, 2), action="append",
                         help="select AMDGPU backend optimization (repeatable, default: 2)")
    prepare.add_argument("--scheduler", choices=SCHEDULERS, action="append",
                         help="select the LLVM machine scheduler (repeatable, default: default)")
    prepare.add_argument("--compare-early-publish", action="store_true",
                         help="add early LDS publication for both-wide gfx90a K0 with prefetch 2")
    prepare.add_argument("--compare-alternating", action="store_true",
                         help="add alternating loop phases to the early LDS publication comparison")
    prepare.add_argument("--keep-observed-schedules", action="store_true",
                         help="include ABI-checked output when LLVM emits a different publication schedule")
    prepare.add_argument("--compare-compact-lds", action="store_true",
                         help="add a two-bank LDS layout without periodic operand padding")
    prepare.add_argument("--compare-masked-a", action="store_true",
                         help="compare standard gfx1250 A edge loads with LLVM masked loads")
    prepare.add_argument("--compare-wide-k-tail", action="store_true",
                         help="add wide full-K blocks with a scalar tail for gfx90a K0 with prefetch 1")
    prepare.add_argument("--compare-separate-k-tail", action="store_true",
                         help="drain the gfx90a queue before staging the last partial K block")
    for command in (verify, benchmark, trace):
        command.add_argument("--manifest", type=path, required=True)
        command.add_argument("--device", type=int, default=0)
        command.add_argument("--profile", action="append",
                             help="select an exact profile name (repeatable, include the baseline)")
        command.add_argument("--baseline", help="use this built profile as the comparison control")
    verify.add_argument("--conversion-image", type=path,
                        help="check final D with a linked gfx90a, gfx950, or gfx1250 split-K conversion code object")
    fixtures = verify.add_mutually_exclusive_group()
    fixtures.add_argument("--prefetch-fixtures", action="store_true",
                          help="verify the aligned steady loop, K tail and per-operand fallbacks")
    fixtures.add_argument("--pointer-array", action="store_true",
                          help="verify separate per-batch matrix allocations and byte offsets")
    fixtures.add_argument("--split-workspace", action="store_true",
                          help="verify split-K planes on the GPU and apply the final epilogue on the CPU")
    fixtures.add_argument("--direct-epilogue", action="store_true",
                          help="verify null C at beta zero and null A/B at alpha zero")
    for command in (verify, benchmark):
        command.add_argument("--cpu-only", action="store_true",
                             help="check GPU output against CPU GEMM without an installed solution")
    benchmark.add_argument("--warmups", type=int, default=5)
    benchmark.add_argument("--rounds", type=int, default=31)
    benchmark.add_argument("--case", action="append")
    benchmark.add_argument("--time-hipblaslt", action="store_true",
                           help="include the verified installed solution with shared stream-event timing")
    benchmark.add_argument("--hipblaslt-algorithm", type=int, metavar="INDEX",
                           help="select this installed hipBLASLt solution for the named timing cases")
    benchmark.add_argument("--batch-timing", action="store_true",
                           help="time back-to-back launches with a shared launch count per workload")
    benchmark.add_argument("--launches-per-sample", type=int, metavar="COUNT",
                           help="use a fixed count from 1 to 1024 with --batch-timing")
    trace.add_argument("--case", nargs=1, default=["aligned"])
    args = parser.parse_args()
    if getattr(args, "conversion_image", None) and not args.split_workspace:
        parser.error("--conversion-image requires --split-workspace")
    if args.action == "run" and args.cpu_only and args.time_hipblaslt:
        parser.error("--cpu-only cannot be combined with --time-hipblaslt")
    if args.action == "run" and args.launches_per_sample is not None:
        if not args.batch_timing:
            parser.error("--launches-per-sample requires --batch-timing")
        if not 1 <= args.launches_per_sample <= 1024:
            parser.error("--launches-per-sample requires a count from 1 to 1024")
    algorithm = getattr(args, "hipblaslt_algorithm", None)
    if algorithm is not None:
        if not 0 <= algorithm <= 2**31 - 1:
            parser.error("--hipblaslt-algorithm requires a nonnegative 32-bit integer")
        if not args.time_hipblaslt or not args.case:
            parser.error("--hipblaslt-algorithm requires --time-hipblaslt and an explicit --case")
    try:
        if args.action == "build":
            if args.generation_rounds != 0 and args.generation_rounds < 2:
                parser.error("--generation-rounds must be zero or at least two")
            if args.compare_compact_lds and args.target in WAVE32_TARGETS:
                parser.error("--compare-compact-lds requires an LDS-backed K0 target")
            if args.jobs < 1:
                parser.error("--jobs must be positive")
            if args.matrix and (args.prefetch or args.lto):
                parser.error("--matrix selects all prefetch and LTO combinations")
            if args.compare_masked_a and args.target != "gfx1250":
                parser.error("--compare-masked-a requires gfx1250")
            if args.target == "gfx1100" and (args.staging, args.prefetch, args.lto) != (["scalar"], [0], ["off"]):
                parser.error("gfx1100 requires --staging scalar --prefetch 0 --lto off")
            if args.target != "gfx1250" and any(stage in ("wide-transpose", "wide-lds-transpose")
                                               for stage in args.staging or ()):
                parser.error("transposing staging requires --target gfx1250")
            if args.target == "gfx1250" and (not (args.matrix or args.prefetch) or not args.staging):
                parser.error("gfx1250 requires an explicit staging and prefetch selection or --matrix")
            if args.include_gfx1250_wave_fragments and (args.target != "gfx1250" or args.prefetch == [0]):
                parser.error("Wave-fragment comparisons require gfx1250 and prefetch 1 or 2")
            if args.target != TARGET and set(args.scheduler or ()) - {"default"}:
                parser.error("experimental schedulers require --target gfx90a")
            if args.compare_early_publish and args.target != TARGET:
                parser.error("--compare-early-publish requires --target gfx90a")
            if args.lds_b_xor_shift and (args.target != "gfx950" or not (
                    args.include_32x64_mfma32 or args.include_multifragment or args.include_large_tiles
                    or args.include_256_tiles)):
                parser.error("LDS B permutation requires gfx950 and an MFMA32 tile comparison")
            if args.lds_copy:
                if args.target == "gfx950":
                    if not (args.include_multifragment or args.include_large_tiles) or set(args.lds_copy) - set(GFX950_LDS_COPY):
                        parser.error("128-bit LDS copies require gfx950 and a supported wide tile")
                elif (args.target not in ("gfx90a", "gfx942") or set(args.lds_copy) - set(CDNA_LDS_COPY)
                      or args.staging != ["wide"] or args.scheduler or args.compare_compact_lds
                      or args.compare_early_publish or args.compare_alternating or args.compare_wide_k_tail):
                    parser.error("32-bit LDS copies require gfx90a or gfx942, --staging wide and default scheduling")
            if (args.lds_b_padding or args.lds_tail or args.lds_b_read) and not (
                    args.include_32x64_mfma32 or args.include_multifragment or args.include_large_tiles
                    or (args.include_256_tiles and args.lds_tail == ["separate"]
                        and not args.lds_b_padding and not args.lds_b_read)):
                parser.error("LDS variants require --include-32x64-mfma32 or --include-multifragment")
            if (args.include_32x64 or args.include_32x64_256 or args.include_32x64_mfma32
                    or args.include_multifragment or args.include_large_tiles or args.include_256_tiles) and (
                args.target != "gfx950" or args.staging != ["wide"] or ((args.include_32x64 or args.include_32x64_256) and args.prefetch != [2])
                or args.compare_compact_lds or args.compare_early_publish or args.compare_wide_k_tail
            ):
                parser.error("geometry comparisons require gfx950, --staging wide and padded default publication; "
                             "MFMA16 requires --prefetch 2")
            staging = args.staging or DEFAULT_STAGING
            prefetches = args.prefetch or ((0, 1, 2) if args.matrix else (2,))
            if args.compare_early_publish and ("wide" not in staging or 2 not in prefetches):
                parser.error("--compare-early-publish requires --staging wide and prefetch 2")
            if args.compare_alternating and not args.compare_early_publish:
                parser.error("--compare-alternating requires --compare-early-publish")
            if args.keep_observed_schedules and not args.compare_early_publish:
                parser.error("--keep-observed-schedules requires --compare-early-publish")
            if args.compare_wide_k_tail and args.target != TARGET:
                parser.error("--compare-wide-k-tail requires --target gfx90a")
            if args.compare_wide_k_tail and ("wide" not in staging or 1 not in prefetches):
                parser.error("--compare-wide-k-tail requires --staging wide and prefetch 1")
            if args.compare_separate_k_tail and (
                    args.target != TARGET or "wide" not in staging or 1 not in prefetches or args.lds_copy
                    or set(args.scheduler or ()) - {"default"}):
                parser.error("--compare-separate-k-tail requires gfx90a, wide staging, prefetch 1 and default copies and scheduling")
            build(args)
        else:
            if args.device < 0:
                parser.error("use a nonnegative device index")
            if args.action == "run" and (args.rounds < 2 or args.warmups < 0):
                parser.error("use at least two rounds and a nonnegative warmup count")
            raise SystemExit(run_benchmark(args))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"K0 benchmark failed. {error}\n")


if __name__ == "__main__":
    main()
