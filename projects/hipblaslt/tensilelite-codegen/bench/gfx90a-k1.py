# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build K1 ahead of time and compare grouped GEMM outputs on gfx90a or gfx950."""

import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import sys

from gfx90a import (SOURCE, TARGET, digest, distribution, library_directory, measure_generation,
                    path, publish_image, read_production)
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor

BENCH = Path(__file__).resolve().parent
REFERENCE = SOURCE / "tests/fixtures/k1/kernel.s"
PROFILES = ("packed", "external", "hipblaslt")


def linked_abi(llvm, image, target=TARGET):
    elf = subprocess.check_output([
        llvm / "llvm-readobj", "--file-headers", "--notes", "--dyn-symbols",
        "--hex-dump=.rodata", image,
    ], text=True)
    if "SharedObject" not in elf or f"EF_AMDGPU_MACH_AMDGCN_{target.upper()}" not in elf:
        raise ValueError(f"K1 code object is missing its linked {target} ELF target")
    actual = metadata_contract(elf)
    expected = metadata_contract(REFERENCE.read_text())
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (actual["args"] != expected["args"] or actual["version"] != expected["version"]
            or any(actual["kernel"][key] != expected["kernel"][key] for key in fields)):
        raise ValueError(f"Linked {target} K1 changes the original host argument layout")
    descriptor = kernel_descriptor(elf)
    dispatch = {"arguments": 144, "lds": 6528, "user_sgprs": 16 if target == TARGET else 13,
                "preload_length": 10 if target == TARGET else 11, "preload_offset": 0,
                "workgroup_x": 1, "workgroup_y": 1, "workgroup_z": 1,
                "workitem_id": 0, "kernarg_pointer": 1, "wave32": 0}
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
    command = [args.generator, "--emit-config", "k1", "--target", args.target]
    publish_image(command, llvm, args.target, artifacts)
    symbol, descriptor = linked_abi(llvm, image, args.target)
    hashes = tuple(digest(artifact) for artifact in artifacts)
    receipt = {"target": args.target, "symbol": symbol, "assembly_sha256": hashes[0],
               "object_sha256": hashes[1], "code_object_sha256": hashes[2],
               "generator_sha256": digest(args.generator), "reference_sha256": digest(REFERENCE),
               "kernarg_bytes": descriptor["arguments"], "lds_bytes": descriptor["lds"],
               "verification": "pending"}
    if args.generation_rounds:
        receipt["generation"] = measure_generation(command, llvm, args.target, artifacts, hashes,
                                                   args.generation_rounds)
    return image, receipt


def read_samples(rows, rounds, warmups, profiles=PROFILES):
    samples = {}
    for _, round_text, position_text, profile, elapsed in (row for row in rows if row[0] == "sample"):
        round_index, position = int(round_text), int(position_text)
        key = (round_index, profile)
        time_us = float(elapsed)
        if (not 0 <= round_index < rounds or not 0 <= position < len(profiles)
                or profile != profiles[(round_index + position) % len(profiles)]
                or key in samples or not math.isfinite(time_us) or time_us <= 0):
            raise ValueError("Invalid or duplicate grouped GEMM timing sample")
        samples[key] = time_us
    if len(samples) != rounds * len(profiles):
        raise ValueError("Missing grouped GEMM timing samples")
    if rounds == 0:
        return {}
    elapsed = {profile: [samples[index, profile] for index in range(rounds)] for profile in profiles}
    report = {"rounds": rounds, "warmups": warmups,
            "measurement": "HIP-event elapsed time for one complete grouped dispatch",
            "device_us": {profile: distribution(times) for profile, times in elapsed.items()}}
    if "hipblaslt" in profiles:
        reference = elapsed["hipblaslt"]
        report["paired_change_percent_vs_hipblaslt"] = {
            profile: distribution([100 * (candidate / baseline - 1)
                                   for candidate, baseline in zip(elapsed[profile], reference, strict=True)])
            for profile in ("packed", "external")}
    return report


def read_receipt(output, rounds, warmups, target=TARGET, *, cpu_only=False):
    rows = [line.split("\t") for line in output.splitlines()]
    devices = [row[1:] for row in rows if row[0] == "device"]
    problems = [row[1:] for row in rows if row[0] == "problem"]
    verified = [row[1:] for row in rows if row[0] == "verified"]
    if (len(devices) != 1 or len(devices[0]) != 5 or devices[0][1].split(":", 1)[0] != target
            or verified != [["packed", "external"]]):
        raise ValueError(f"Missing {target} device identity or K1 grouped verification")
    proof_position = next(i for i, row in enumerate(rows) if row[0] == "verified")
    if any(row[0] == "sample" for row in rows[:proof_position]):
        raise ValueError("Grouped GEMM timing started before correctness passed")
    if len(problems) != 3 or len({problem[0] for problem in problems if problem}) != 3:
        raise ValueError("Expected all three grouped GEMM records in the verification")
    device_fields = ("name", "target", "compute_units", "driver", "runtime")
    problem_fields = ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "stride_c", "stride_d",
                      "batch_stride_a", "batch_stride_b", "batch_stride_c", "batch_stride_d", "beta",
                      "workgroups")
    receipt = {"device": dict(zip(device_fields, devices[0], strict=True)),
               "problems": [dict(zip(problem_fields, row, strict=True)) for row in problems],
               "verified_routes": verified[0]}
    if cpu_only:
        if any(row[0] == "hipblaslt" for row in rows):
            raise ValueError("Unexpected installed solution in the CPU-only comparison")
        receipt["reference"] = "cpu"
    else:
        production = read_production(rows)
        if not all(production[field] for field in ("revision", "solution_name", "kernel_name")):
            raise ValueError("Missing the installed hipBLASLt grouped solution identity")
        receipt["hipblaslt"] = production
    if timings := read_samples(rows, rounds, warmups, PROFILES[:2] if cpu_only else PROFILES):
        receipt["timings"] = timings
    return receipt


def verify(args, image, symbol):
    link = []
    for library in dict.fromkeys(library_directory(args.rocm, name) for name in ("hipblaslt", "amdhip64")):
        link.extend(("-L", library, f"-Wl,-rpath,{library}"))
    exe = args.output / "k1-bench"
    subprocess.run([args.compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-D__HIP_PLATFORM_AMD__", "-isystem", args.rocm / "include", BENCH / "k1-bench.cpp",
                    *link, "-lhipblaslt", "-lamdhip64", "-o", exe], check=True)
    log = args.output / "k1.check.tsv"
    reference = ["--cpu-only"] if args.cpu_only else []
    result = subprocess.run([exe, "--target", args.target, *reference, str(args.device), symbol, image,
                             str(args.warmups), str(args.rounds)],
                            text=True, capture_output=True)
    log.write_text(result.stdout)
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"K1 comparison exited {result.returncode}")
    return read_receipt(result.stdout, args.rounds, args.warmups, args.target, cpu_only=args.cpu_only)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generator", type=path, required=True, help="generator-llvm-ordinary executable")
    parser.add_argument("--output", type=path, required=True, help="new directory for code object and check result")
    parser.add_argument("--rocm", type=path, default=path(os.environ.get("ROCM_PATH", "/opt/rocm")))
    parser.add_argument("--llvm-bin", type=path)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--device", type=int, default=0)
    parser.add_argument("--target", choices=(TARGET, "gfx950"), default=TARGET)
    parser.add_argument("--cpu-only", action="store_true", help="verify GPU results against CPU grouped GEMM")
    parser.add_argument("--generation-rounds", type=int, default=0,
                        help="record host generation, assembly and link wall times")
    parser.add_argument("--build-only", action="store_true", help="assemble and link K1 without using a GPU")
    parser.add_argument("--rounds", type=int, default=0,
                        help="optionally time at least three interleaved rounds after correctness passes")
    parser.add_argument("--warmups", type=int, default=5, help="warmup dispatches per profile when timing")
    args = parser.parse_args()
    if args.generation_rounds != 0 and args.generation_rounds < 2:
        parser.error("--generation-rounds must be zero or at least two")
    if args.device < 0:
        parser.error("use a nonnegative device index")
    if (args.rounds != 0 and args.rounds < 3) or args.warmups < 0:
        parser.error("use zero or at least three rounds and a nonnegative warmup count")
    if args.build_only and args.rounds:
        parser.error("--rounds requires a GPU verification run")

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
