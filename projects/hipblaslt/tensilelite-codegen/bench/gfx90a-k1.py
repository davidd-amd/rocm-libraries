# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build K1 ahead of time and compare grouped GEMM outputs on CDNA and RDNA targets."""

import argparse
import json
import math
import os
import re
from pathlib import Path
import subprocess
import sys

from gfx90a import (SOURCE, TARGET, TARGETS, WAVE32_TARGETS, WIDE_OPERAND, digest, distribution,
                    library_directory, measure_generation, path, publish_image, read_production,
                    select_profiles)
from test_k0_composition import metadata_contract
from test_llvm_gfx1250 import lds_bytes, verify_staging
from test_llvm_ordinary_kernel import kernel_descriptor

BENCH = Path(__file__).resolve().parent
REFERENCE = SOURCE / "tests/fixtures/k1/kernel.s"
CDNA_TARGETS = ("gfx90a", "gfx942", "gfx950")
DEFAULT_TILE = (16, 16)
CDNA_TILE_LDS = {DEFAULT_TILE: 6528, (16, 32): 7808, (32, 16): 7552, (32, 32): 12928}
PROFILES = ("packed", "external", "hipblaslt")
ALIGNED_RECORDS = ("16x16", "32x16", "16x32")
LATE_RECORDS = tuple({5: "early", 64: "middle", 128: "late"}.get(index, "empty") for index in range(129))
SKEWED_RECORDS = ("tiny-tail", "many-tiles", "skinny-batched", "both-edges-beta",
                  "large-batched", "tiny-beta", "three-batches", "n-edge-tail",
                  "late-batched-beta")


def workgroup_threads(target, tile):
    return 32 if target in WAVE32_TARGETS else tile[0] * tile[1] // 4


def linked_abi(llvm, image, target=TARGET, *, tile=DEFAULT_TILE, expected_lds=None):
    elf = subprocess.check_output([
        llvm / "llvm-readobj", "--file-headers", "--notes", "--dyn-symbols",
        "--hex-dump=.rodata", image,
    ], text=True)
    if "SharedObject" not in elf or f"EF_AMDGPU_MACH_AMDGCN_{target.upper()}" not in elf:
        raise ValueError(f"K1 code object is missing its linked {target} ELF target")
    actual = metadata_contract(elf)
    expected = metadata_contract(REFERENCE.read_text())
    expected["kernel"]["max_flat_workgroup_size"] = str(workgroup_threads(target, tile))
    if target in WAVE32_TARGETS:
        expected["kernel"]["wavefront_size"] = "32"
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (actual["args"] != expected["args"] or actual["version"] != expected["version"]
            or any(actual["kernel"][key] != expected["kernel"][key] for key in fields)):
        raise ValueError(f"Linked {target} K1 changes the original host argument layout")
    descriptor = kernel_descriptor(elf)
    dispatch = {"arguments": 144, "lds": CDNA_TILE_LDS[tile], "user_sgprs": 16 if target == TARGET else 13,
                "preload_length": 10 if target == TARGET else 11, "preload_offset": 0,
                "workgroup_x": 1, "workgroup_y": 1, "workgroup_z": 1,
                "workitem_id": 0, "kernarg_pointer": 1, "wave32": 0}
    if target in WAVE32_TARGETS:
        allowed_lds = (0, 1024, 2048) if target == "gfx1250" else (0,)
        if expected_lds is None and descriptor["lds"] not in allowed_lds:
            raise ValueError(f"Linked {target} K1 has an unsupported LDS size")
        dispatch.update(lds=descriptor["lds"] if expected_lds is None else expected_lds,
                        user_sgprs=2 if target == "gfx1250" else 13, preload_length=0, wave32=1)
    if any(descriptor[key] != value for key, value in dispatch.items()):
        raise ValueError(f"Linked {target} K1 has an unexpected dispatch descriptor")
    symbol = actual["kernel"]["name"]
    exports = elf.partition("DynamicSymbols [")[2].partition("\n]")[0]
    if any(f"Name: {entry} (" not in exports for entry in (symbol, symbol + ".kd")):
        raise ValueError("K1 code object is missing its kernel or descriptor export")
    return symbol, descriptor


def build(args):
    llvm = args.llvm_bin or args.rocm / "lib/llvm/bin"
    artifacts = tuple(args.output / f"k1.{suffix}" for suffix in ("s", "o", "hsaco"))
    _, _, image = artifacts
    tile = args.tile_rows, args.tile_columns
    instruction = "mfma16" if args.target in CDNA_TARGETS else "wmma32"
    config = f"k1-{tile[0]}x{tile[1]}-{instruction}" if tile != DEFAULT_TILE else "k1"
    command = [args.generator, "--emit-config", config, "--target", args.target]
    options = ("--prefetch", str(args.prefetch)) if args.prefetch is not None else ()
    publish_image(command, llvm, args.target, artifacts, generator_options=options)
    expected_lds = None
    if args.target == "gfx1250":
        verify_staging(artifacts[0].read_text(), args.staging, args.prefetch or 0, "k1",
                       a_fragments=tile[0] // 16, b_fragments=tile[1] // 16)
        expected_lds = lds_bytes(args.staging, "k1", b_fragments=tile[1] // 16)
    symbol, descriptor = linked_abi(llvm, image, args.target, tile=tile, expected_lds=expected_lds)
    hashes = tuple(digest(artifact) for artifact in artifacts)
    receipt = {"target": args.target, "symbol": symbol, "assembly_sha256": hashes[0],
               "object_sha256": hashes[1], "code_object_sha256": hashes[2],
               "generator_sha256": digest(args.generator), "reference_sha256": digest(REFERENCE),
               "kernarg_bytes": descriptor["arguments"], "lds_bytes": descriptor["lds"],
               "tile_rows": tile[0], "tile_columns": tile[1], "workgroup_threads": workgroup_threads(args.target, tile),
               "verification": "pending"}
    if args.target in WAVE32_TARGETS:
        receipt.update(prefetch=args.prefetch or 0, staging=args.staging)
    elif tile != DEFAULT_TILE:
        receipt.update(prefetch=2 if args.prefetch is None else args.prefetch, staging="scalar")
    if args.generation_rounds:
        receipt["generation"] = measure_generation(command, llvm, args.target, artifacts, hashes,
                                                   args.generation_rounds, generator_options=options)
    return image, receipt


def sample_index(round_index, position, count, balanced):
    if not balanced:
        return (round_index + position) % count
    if count % 2 and round_index // count % 2:
        position = count - position - 1
    offset = (position + 1) // 2 if position % 2 else count - position // 2
    return (round_index + offset) % count


def matched_positions(samples, rounds, profiles, reference, balanced):
    count = len(profiles)
    period = 2 * count if balanced and count % 2 else count
    if rounds < period:
        return {}
    by_profile = {profile: [] for profile in profiles}
    for cycle in range(0, rounds - period + 1, period):
        for position in range(count):
            for round_index in range(cycle, cycle + period):
                profile = profiles[sample_index(round_index, position, count, balanced)]
                by_profile[profile].append(samples[round_index, profile])
    return {profile: distribution([100 * (candidate / control - 1)
                                   for candidate, control in zip(times, by_profile[reference], strict=True)])
            for profile, times in by_profile.items() if profile != reference}


def read_samples(rows, rounds, warmups, profiles=PROFILES, *, baseline=None, launches=1, balanced=False):
    batch_rows = [row[1:] for row in rows if row[0] == "launches_per_sample"]
    if (batch_rows and (batch_rows != [[str(launches)]] or rounds == 0)
            or not batch_rows and rounds and launches != 1):
        raise ValueError("Grouped GEMM launches per sample differ from the request")
    order = "balanced" if balanced else "rotating"
    orders = [row[1:] for row in rows if row[0] == "sample_order"]
    if (orders and (orders != [[order]] or rounds == 0) or not orders and rounds and balanced):
        raise ValueError("Grouped timing order differs from the request")
    samples = {}
    for _, round_text, position_text, profile, elapsed in (row for row in rows if row[0] == "sample"):
        round_index, position = int(round_text), int(position_text)
        key = (round_index, profile)
        time_us = float(elapsed)
        if (not 0 <= round_index < rounds or not 0 <= position < len(profiles)
                or profile != profiles[sample_index(round_index, position, len(profiles), balanced)]
                or key in samples or not math.isfinite(time_us) or time_us <= 0):
            raise ValueError("Invalid or duplicate grouped GEMM timing sample")
        samples[key] = time_us
    if len(samples) != rounds * len(profiles):
        raise ValueError("Missing grouped GEMM timing samples")
    if rounds == 0:
        return {}
    elapsed = {profile: [samples[index, profile] for index in range(rounds)] for profile in profiles}
    report = {"rounds": rounds, "warmups": warmups,
            "launches_per_sample": launches,
            "sample_order": order,
            "measurement": "HIP-event elapsed time per grouped dispatch",
            "device_us": {profile: distribution(times) for profile, times in elapsed.items()}}
    if baseline is not None:
        report["samples_us"] = elapsed
        report["paired_change_percent_vs_baseline"] = {
            profile: distribution([100 * (candidate / control - 1)
                                   for candidate, control in zip(times, elapsed[baseline], strict=True)])
            for profile, times in elapsed.items() if profile != baseline}
        report["position_matched_change_percent_vs_baseline"] = matched_positions(
            samples, rounds, profiles, baseline, balanced)
    if "hipblaslt" in profiles:
        reference = elapsed["hipblaslt"]
        report["paired_change_percent_vs_hipblaslt"] = {
            profile: distribution([100 * (candidate / control - 1)
                                   for candidate, control in zip(times, reference, strict=True)])
            for profile, times in elapsed.items() if profile != "hipblaslt"}
        report["position_matched_change_percent_vs_hipblaslt"] = matched_positions(
            samples, rounds, profiles, "hipblaslt", balanced)
    return report


def read_receipt(output, rounds, warmups, target=TARGET, *, cpu_only=False, image_profiles=None,
                 baseline=None, skewed_records=False, aligned_records=False, late_records=False,
                 skewed_order="original", launches=1, balanced=False, module_count=None,
                 share_module=False, tiles=None):
    rows = [line.split("\t") for line in output.splitlines()]
    devices = [row[1:] for row in rows if row[0] == "device"]
    problems = [row[1:] for row in rows if row[0] == "problem"]
    verified = [row[1:] for row in rows if row[0] == "verified"]
    expected_profiles = tuple(image_profiles) if image_profiles is not None else PROFILES[:2]
    if (len(devices) != 1 or len(devices[0]) != 5 or devices[0][1].split(":", 1)[0] != target
            or verified != [list(expected_profiles)]):
        raise ValueError(f"Missing {target} device identity or K1 grouped verification")
    proof_position = next(i for i, row in enumerate(rows) if row[0] == "verified")
    if any(row[0] == "sample" for row in rows[:proof_position]):
        raise ValueError("Grouped GEMM timing started before correctness passed")
    if image_profiles is not None and rounds and [row for row in rows if row[0] == "postverified"] != [["postverified"]]:
        raise ValueError("Missing final grouped GEMM verification")
    if image_profiles is not None and rounds:
        last_sample = max((i for i, row in enumerate(rows) if row[0] == "sample"), default=-1)
        final_proof = rows.index(["postverified"])
        if final_proof <= last_sample or final_proof <= proof_position:
            raise ValueError("Grouped GEMM post-verification preceded timing")
    names = tuple(problem[0] for problem in problems if problem)
    if skewed_records:
        if set(names) != set(SKEWED_RECORDS) or len(names) != len(SKEWED_RECORDS):
            raise ValueError("Expected all nine skewed grouped records")
        expected_names = SKEWED_RECORDS
        if skewed_order != "original":
            counts = {problem[0]: int(problem[-1]) for problem in problems}
            expected_names = tuple(sorted(expected_names, key=counts.__getitem__,
                                          reverse=skewed_order == "largest-first"))
        if names != expected_names:
            raise ValueError("Expected all nine skewed grouped records in dispatch order")
        fixture = "skewed-nine-records"
        if skewed_order != "original":
            fixture += f"-{skewed_order}"
    elif aligned_records:
        if names != ALIGNED_RECORDS:
            raise ValueError("Expected all three aligned grouped records in dispatch order")
        fixture = "aligned-three-records"
    elif late_records:
        if names != LATE_RECORDS:
            raise ValueError("Expected all 129 grouped records, including the three nonempty records in order")
        expected_groups = {5: "1", 64: "2", 128: "2"}
        if any(problem[-1] != expected_groups.get(i, "0") for i, problem in enumerate(problems)):
            raise ValueError("K1 late-record workgroup counts differ from the fixture")
        fixture = "late-129-records"
    else:
        if len(names) != 3 or len(set(names)) != 3:
            raise ValueError("Expected all three grouped GEMM records in the verification")
        fixture = "existing-three-records"
    device_fields = ("name", "target", "compute_units", "driver", "runtime")
    problem_fields = ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "stride_c", "stride_d",
                      "batch_stride_a", "batch_stride_b", "batch_stride_c", "batch_stride_d", "beta",
                      "workgroups")
    receipt = {"device": dict(zip(device_fields, devices[0], strict=True)),
               "problems": [dict(zip(problem_fields, row, strict=True)) for row in problems],
               "verified_routes": verified[0],
               "fixture": fixture}
    modules = [row[1:] for row in rows if row[0] == "module_loading"]
    if module_count is not None:
        mode = "shared" if share_module else "separate"
        if modules != [[mode, str(module_count)]]:
            raise ValueError("K1 loaded module count differs from the requested control")
        receipt["module_loading"] = {"mode": mode, "loaded_modules": module_count}
    tiles = tiles or {}
    grids = [row[1:] for row in rows if row[0] == "launch-grid"]
    if grids or any(tile != (16, 16) for tile in tiles.values()):
        expected = []
        for name in expected_profiles:
            height, width = tiles.get(name, (16, 16))
            groups = sum((int(problem["m"]) + height - 1) // height *
                         ((int(problem["n"]) + width - 1) // width) * int(problem["batches"])
                         for problem in receipt["problems"])
            expected.append([name, str(height), str(width), str(groups)])
        if grids != expected:
            raise ValueError("K1 launch packets do not match the expected tile geometry and grid")
        receipt["launch_grids"] = {name: {"macro_tile": [int(height), int(width)], "workgroups": int(groups)}
                                   for name, height, width, groups in grids}
    threads = [row[1:] for row in rows if row[0] == "launch-threads"]
    if threads or (target in CDNA_TARGETS and any(tile != DEFAULT_TILE for tile in tiles.values())):
        expected = [[name, str(workgroup_threads(target, tiles.get(name, DEFAULT_TILE)))]
                    for name in expected_profiles]
        if threads != expected:
            raise ValueError("K1 dispatch used the wrong number of threads for a profile")
        receipt["workgroup_threads"] = {name: int(count) for name, count in threads}
    if cpu_only:
        if any(row[0] == "hipblaslt" for row in rows):
            raise ValueError("Unexpected installed solution in the CPU-only comparison")
        receipt["reference"] = "cpu"
    else:
        production = read_production(rows)
        if not all(production[field] for field in ("revision", "solution_name", "kernel_name")):
            raise ValueError("Missing the installed hipBLASLt grouped solution identity")
        receipt["hipblaslt"] = production
    sample_profiles = expected_profiles if cpu_only else (*expected_profiles, "hipblaslt")
    if timings := read_samples(rows, rounds, warmups, sample_profiles, baseline=baseline,
                               launches=launches, balanced=balanced):
        receipt["timings"] = timings
    return receipt


def build_benchmark(args):
    link = []
    for library in dict.fromkeys(library_directory(args.rocm, name) for name in ("hipblaslt", "amdhip64")):
        link.extend(("-L", library, f"-Wl,-rpath,{library}"))
    exe = args.output / "k1-bench"
    subprocess.run([args.compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-D__HIP_PLATFORM_AMD__", "-isystem", args.rocm / "include", BENCH / "k1-bench.cpp",
                    *link, "-lhipblaslt", "-lamdhip64", "-o", exe], check=True)
    return exe


def fixture_args(args):
    if args.aligned_records:
        return ["--aligned-records"]
    if args.skewed_records:
        fixture = ["--skewed-records"]
        if args.skewed_order != "original":
            fixture.extend(("--skewed-order", args.skewed_order))
        return fixture
    if args.late_records:
        return ["--late-records"]
    return []


def timing_args(args):
    flags = []
    if args.launches_per_sample > 1:
        flags.extend(("--launches-per-sample", str(args.launches_per_sample)))
    if args.balanced_order:
        flags.append("--balanced-order")
    if args.share_module:
        flags.append("--share-module")
    return flags


def verify(args, image, symbol):
    exe = build_benchmark(args)
    log = args.output / "k1.check.tsv"
    reference = ["--cpu-only"] if args.cpu_only else []
    fixture = fixture_args(args)
    timing = timing_args(args)
    geometry = args.tile_rows, args.tile_columns
    tile = ["--tile", f"{geometry[0]}x{geometry[1]}"] if geometry != (16, 16) else []
    result = subprocess.run([exe, "--target", args.target, *reference, *fixture, *timing, *tile,
                             str(args.device), symbol, image,
                             str(args.warmups), str(args.rounds)],
                            text=True, capture_output=True)
    log.write_text(result.stdout)
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"K1 comparison exited {result.returncode}")
    return read_receipt(result.stdout, args.rounds, args.warmups, args.target, cpu_only=args.cpu_only,
                        skewed_records=args.skewed_records, aligned_records=args.aligned_records,
                        skewed_order=args.skewed_order,
                        launches=args.launches_per_sample,
                        balanced=args.balanced_order, module_count=1,
                        late_records=args.late_records, tiles=dict.fromkeys(PROFILES[:2], geometry))


def load_matrix(manifest, target, llvm, *, selected=None, baseline=None):
    spec = json.loads(manifest.read_text())
    if spec.get("version") != 1 or spec.get("target") != target:
        raise ValueError("K1 image manifest version or target does not match")
    profiles = spec.get("profiles")
    if not isinstance(profiles, dict) or len(profiles) < 2 or spec.get("baseline") not in profiles:
        raise ValueError("K1 manifest requires at least two named profiles and a known baseline")
    baseline = baseline or spec["baseline"]
    profiles = select_profiles(profiles, selected, baseline)
    if len(profiles) < 2:
        raise ValueError("Select at least two distinct profiles for a grouped K1 comparison")
    spec = {**spec, "profiles": profiles, "baseline": baseline}
    images = {}
    symbol = None
    for name, profile in profiles.items():
        if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]*", name) or name in {"baseline-repeat", "hipblaslt"}:
            raise ValueError(f"Invalid or reserved K1 profile {name}")
        tile = profile.get("tile_rows", 16), profile.get("tile_columns", 16)
        if any(type(size) is not int or size not in (16, 32) for size in tile):
            raise ValueError(f"Invalid K1 tile geometry for {name}")
        depth = profile.get("prefetch")
        if tile != DEFAULT_TILE and not (target in CDNA_TARGETS + ("gfx1250",) and
                type(depth) is int and depth in ((1, 2) if target == "gfx1250" else (0, 1, 2))):
            raise ValueError(f"Invalid K1 tile geometry for {name}")
        threads = profile.get("workgroup_threads")
        if ("workgroup_threads" in profile or target in CDNA_TARGETS and tile != DEFAULT_TILE) and (
                type(threads) is not int or threads != workgroup_threads(target, tile)):
            raise ValueError(f"Invalid K1 workgroup thread count for {name}")
        image = (manifest.parent / profile["file"]).resolve()
        if digest(image) != profile["sha256"]:
            raise ValueError(f"K1 image checksum mismatch for {name}")
        stage = profile.get("staging")
        if target == "gfx1250" and stage is not None and stage not in ("scalar", *WIDE_OPERAND):
            raise ValueError(f"Unsupported gfx1250 K1 staging for {name}")
        expected_lds = (lds_bytes(stage, "k1", b_fragments=tile[1] // 16)
                        if target == "gfx1250" and stage is not None else None)
        image_symbol, descriptor = linked_abi(llvm, image, target, tile=tile, expected_lds=expected_lds)
        if "lds_bytes" in profile and profile["lds_bytes"] != descriptor["lds"]:
            raise ValueError(f"K1 LDS receipt differs from the linked descriptor for {name}")
        if symbol is not None and symbol != image_symbol:
            raise ValueError("K1 images use different launch symbols")
        symbol = image_symbol
        images[name] = image
    return spec, images, symbol


def run_matrix(args):
    spec, images, symbol = load_matrix(args.manifest, args.target, args.llvm_bin or args.rocm / "lib/llvm/bin",
                                      selected=args.profile, baseline=args.baseline)
    images["baseline-repeat"] = images[spec["baseline"]]
    exe = build_benchmark(args)
    reference = ["--cpu-only"] if args.cpu_only else []
    fixture = fixture_args(args)
    timing = timing_args(args)
    profiles = [item for name, image in images.items() for item in (name, image)]
    module_count = len(set(images.values())) if args.share_module else len(images)
    profile_tiles = {}
    for name in images:
        profile = spec["profiles"][spec["baseline"] if name == "baseline-repeat" else name]
        profile_tiles[name] = profile.get("tile_rows", 16), profile.get("tile_columns", 16)
    extra = [f"{name}={height}x{width}" for name, (height, width) in profile_tiles.items()
             if (height, width) != (16, 16)]
    tile = ["--profile-tiles", ",".join(extra)] if extra else []
    receipt = {"manifest_sha256": digest(args.manifest), "target": args.target, "profiles": spec["profiles"],
               "baseline": spec["baseline"], "alias": {"baseline-repeat": spec["baseline"]}, "routes": {}}
    for route in PROFILES[:2]:
        command = [exe, "--target", args.target, *reference, *fixture, *timing, *tile, "--matrix", str(args.device),
                   str(args.warmups), str(args.rounds), route, symbol, *profiles]
        result = subprocess.run(command, text=True, capture_output=True)
        (args.output / f"k1.{route}.tsv").write_text(result.stdout)
        if result.returncode:
            raise ValueError(result.stderr.strip() or f"K1 {route} comparison exited {result.returncode}")
        route_receipt = read_receipt(result.stdout, args.rounds, args.warmups, args.target,
                                     cpu_only=args.cpu_only, image_profiles=images,
                                     baseline=spec["baseline"], skewed_records=args.skewed_records,
                                     skewed_order=args.skewed_order,
                                     launches=args.launches_per_sample,
                                     balanced=args.balanced_order, module_count=module_count,
                                     share_module=args.share_module,
                                     aligned_records=args.aligned_records, late_records=args.late_records,
                                     tiles=profile_tiles)
        route_receipt["verified_profiles"] = route_receipt.pop("verified_routes")
        if first := receipt["routes"].get("packed"):
            if any(route_receipt.get(key) != first.get(key)
                   for key in ("device", "problems", "launch_grids", "workgroup_threads")):
                raise ValueError("Grouped routes ran on different devices, records or grids")
        receipt["routes"][route] = route_receipt
    for name, profile in spec["profiles"].items():
        if digest(images[name]) != profile["sha256"]:
            raise ValueError(f"K1 image changed during the comparison for {name}")
    (args.output / "verification.json").write_text(json.dumps({"verification": "pass", **receipt}, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--generator", type=path, help="generator-llvm-ordinary executable")
    inputs.add_argument("--manifest", type=path, help="versioned prebuilt K1 image matrix")
    parser.add_argument("--output", type=path, required=True, help="new directory for code object and check result")
    parser.add_argument("--profile", action="append", help="select an exact profile name with --manifest")
    parser.add_argument("--baseline", help="compare against this profile from the manifest")
    parser.add_argument("--rocm", type=path, default=path(os.environ.get("ROCM_PATH", "/opt/rocm")))
    parser.add_argument("--llvm-bin", type=path)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--device", type=int, default=0)
    parser.add_argument("--target", choices=TARGETS, default=TARGET)
    parser.add_argument("--prefetch", type=int, choices=(0, 1, 2), help="K1 global-read lookahead")
    parser.add_argument("--tile-rows", type=int, choices=(16, 32), default=16,
                        help="K1 grouped tile height")
    parser.add_argument("--tile-columns", type=int, choices=(16, 32), default=16,
                        help="K1 grouped tile width")
    parser.add_argument("--staging", choices=("scalar", "wide-a", "wide-b", "wide", "wide-transpose", "wide-lds-transpose"), default="scalar",
                        help="expected TL_LLVM_GFX1250_K1_STAGING for a prefetch build")
    fixtures = parser.add_mutually_exclusive_group()
    fixtures.add_argument("--skewed-records", action="store_true", help="use the nine-record grouped GEMM holdout")
    fixtures.add_argument("--aligned-records", action="store_true", help="use the three fully aligned GEMM records")
    fixtures.add_argument("--late-records", action="store_true",
                          help="use 129 grouped records with work in only records 5, 64 and 128 (zero-based)")
    parser.add_argument("--skewed-order", choices=("original", "largest-first", "smallest-first"),
                        default="original", help="order the skewed records by their 16x16 workgroup counts")
    parser.add_argument("--cpu-only", action="store_true", help="verify GPU results against CPU grouped GEMM")
    parser.add_argument("--generation-rounds", type=int, default=0,
                        help="record host generation, assembly and link wall times")
    parser.add_argument("--build-only", action="store_true", help="assemble and link K1 without using a GPU")
    parser.add_argument("--rounds", type=int, default=0,
                        help="optionally time at least three interleaved rounds after correctness passes")
    parser.add_argument("--warmups", type=int, default=5, help="warmup dispatches per profile when timing")
    parser.add_argument("--launches-per-sample", type=int, default=1,
                        help="repeat this many launches per HIP event interval")
    parser.add_argument("--balanced-order", action="store_true",
                        help="balance positions and immediate predecessors within timing rounds")
    parser.add_argument("--share-module", action="store_true",
                        help="reuse one HIP module handle for the same-image matrix control")
    args = parser.parse_args()
    if args.skewed_order != "original" and not args.skewed_records:
        parser.error("--skewed-order requires --skewed-records")
    if args.launches_per_sample < 1 or (args.launches_per_sample > 1 and args.rounds == 0):
        parser.error("--launches-per-sample must be positive and requires timing when greater than one")
    if args.balanced_order and not args.rounds:
        parser.error("--balanced-order requires timing")
    if args.share_module and not args.manifest:
        parser.error("--share-module requires --manifest")
    if args.generation_rounds != 0 and args.generation_rounds < 2:
        parser.error("--generation-rounds must be zero or at least two")
    if args.device < 0:
        parser.error("use a nonnegative device index")
    if (args.rounds != 0 and args.rounds < 3) or args.warmups < 0:
        parser.error("use zero or at least three rounds and a nonnegative warmup count")
    if args.build_only and args.rounds:
        parser.error("--rounds requires a GPU verification run")
    expanded = (args.tile_rows, args.tile_columns) != DEFAULT_TILE
    cdna_tile = args.target in CDNA_TARGETS and expanded
    if args.prefetch is not None and (args.manifest or not (args.target in WAVE32_TARGETS or cdna_tile)):
        parser.error("--prefetch requires a wave32 or expanded CDNA --generator build")
    if args.target == "gfx1100" and args.prefetch not in (None, 0):
        parser.error("gfx1100 requires --prefetch 0")
    if expanded and (args.manifest or not (cdna_tile or args.target == "gfx1250" and args.prefetch in (1, 2))):
        parser.error("expanded dimensions require a CDNA --generator build or gfx1250 with prefetch 1 or 2")
    if args.staging != "scalar" and (args.target != "gfx1250" or args.prefetch not in (1, 2)):
        parser.error("wide staging requires gfx1250 K1 prefetch 1 or 2")

    if not args.manifest and (args.profile or args.baseline):
        parser.error("--profile and --baseline require --manifest")
    if args.manifest:
        if args.build_only or args.generation_rounds:
            parser.error("--manifest uses prebuilt images and their recorded generation costs")
        try:
            args.output.mkdir(parents=True)
            run_matrix(args)
        except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"{args.target} K1 matrix failed. {error}\n")
        return 0

    try:
        args.output.mkdir(parents=True)
        image, receipt = build(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{args.target} K1 build failed. {error}\n")
    if args.build_only:
        (args.output / "verification.json").write_text(json.dumps(receipt, indent=2) + "\n")
        print(f"Built {image} and checked the linked K1 launch ABI.")
        return 0
    try:
        receipt.update(verify(args, image, receipt["symbol"]))
        receipt["verification"] = "pass"
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        receipt["verification"] = "fail"
        receipt["error"] = str(error)
    (args.output / "verification.json").write_text(json.dumps(receipt, indent=2) + "\n")
    if receipt["verification"] == "fail":
        parser.exit(1, f"{args.target} K1 verification failed. {receipt['error']}\n")
    reference = "CPU GEMM"
    if "hipblaslt" in receipt:
        reference += f" and installed hipBLASLt (algo {receipt['hipblaslt']['algorithm_index']})"
    print(f"K1 packed and external grouped outputs match {reference}.")
    if timings := receipt.get("timings"):
        for profile, data in timings["device_us"].items():
            delta = timings.get("paired_change_percent_vs_hipblaslt", {}).get(profile)
            comparison = f" ({delta['median']:+.2f}% paired vs hipBLASLt)" if delta else ""
            print(f"{profile:9s} {data['median']:9.3f} µs per grouped dispatch{comparison}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
