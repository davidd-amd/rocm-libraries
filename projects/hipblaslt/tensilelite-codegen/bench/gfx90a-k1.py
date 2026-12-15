# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build gfx90a K1 ahead of time and compare grouped GEMM outputs."""

import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import sys

from gfx90a import SOURCE, TARGET, digest, distribution, library_directory, path, read_production
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor

BENCH = Path(__file__).resolve().parent
REFERENCE = SOURCE / "tests/fixtures/k1/kernel.s"
PROFILES = ("packed", "external", "hipblaslt")


def linked_abi(llvm, image):
    elf = subprocess.check_output([
        llvm / "llvm-readobj", "--file-headers", "--notes", "--dyn-symbols",
        "--hex-dump=.rodata", image,
    ], text=True)
    if "SharedObject" not in elf or "EF_AMDGPU_MACH_AMDGCN_GFX90A" not in elf:
        raise ValueError("K1 code object is missing its linked gfx90a ELF target")
    actual = metadata_contract(elf)
    expected = metadata_contract(REFERENCE.read_text())
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (actual["args"] != expected["args"] or actual["version"] != expected["version"]
            or any(actual["kernel"][key] != expected["kernel"][key] for key in fields)):
        raise ValueError("Linked gfx90a K1 changes the original host argument layout")
    descriptor = kernel_descriptor(elf)
    dispatch = {"arguments": 144, "lds": 6528, "user_sgprs": 16,
                "preload_length": 10, "preload_offset": 0,
                "workgroup_x": 1, "workgroup_y": 1, "workgroup_z": 1,
                "workitem_id": 0, "kernarg_pointer": 1, "wave32": 0}
    if any(descriptor[key] != value for key, value in dispatch.items()):
        raise ValueError("Linked gfx90a K1 has an unexpected dispatch descriptor")
    symbol = actual["kernel"]["name"]
    exports = elf.partition("DynamicSymbols [")[2].partition("\n]")[0]
    if any(f"Name: {entry} (" not in exports for entry in (symbol, symbol + ".kd")):
        raise ValueError("K1 code object is missing its kernel or descriptor export")
    return symbol, descriptor


def build(args):
    llvm = args.llvm_bin or args.rocm / "lib/llvm/bin"
    asm, obj, image = (args.output / f"k1.{suffix}" for suffix in ("s", "o", "hsaco"))
    subprocess.run([args.generator, "--emit-config", "k1", "--target", TARGET, "--output", asm], check=True)
    subprocess.run([llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", f"-mcpu={TARGET}",
                    "-filetype=obj", asm, "-o", obj], check=True)
    subprocess.run([llvm / "ld.lld", "-shared", "--no-undefined", obj, "-o", image], check=True)
    symbol, descriptor = linked_abi(llvm, image)
    return image, {"target": TARGET, "symbol": symbol, "assembly_sha256": digest(asm),
                   "code_object_sha256": digest(image), "generator_sha256": digest(args.generator),
                   "reference_sha256": digest(REFERENCE),
                   "kernarg_bytes": descriptor["arguments"], "lds_bytes": descriptor["lds"],
                   "verification": "pending"}


def read_samples(rows, rounds, warmups):
    samples = {}
    for _, round_text, position_text, profile, elapsed in (row for row in rows if row[0] == "sample"):
        round_index, position = int(round_text), int(position_text)
        key = (round_index, profile)
        time_us = float(elapsed)
        if (not 0 <= round_index < rounds or not 0 <= position < len(PROFILES)
                or profile != PROFILES[(round_index + position) % len(PROFILES)]
                or key in samples or not math.isfinite(time_us) or time_us <= 0):
            raise ValueError("Invalid or duplicate grouped GEMM timing sample")
        samples[key] = time_us
    if len(samples) != rounds * len(PROFILES):
        raise ValueError("Missing grouped GEMM timing samples")
    if rounds == 0:
        return {}
    elapsed = {profile: [samples[index, profile] for index in range(rounds)] for profile in PROFILES}
    reference = elapsed["hipblaslt"]
    return {"rounds": rounds, "warmups": warmups,
            "measurement": "HIP-event elapsed time for one complete grouped dispatch",
            "device_us": {profile: distribution(times) for profile, times in elapsed.items()},
            "paired_change_percent_vs_hipblaslt": {
                profile: distribution([100 * (candidate / baseline - 1)
                                       for candidate, baseline in zip(elapsed[profile], reference, strict=True)])
                for profile in PROFILES[:2]}}


def read_receipt(output, rounds, warmups):
    rows = [line.split("\t") for line in output.splitlines()]
    devices = [row[1:] for row in rows if row[0] == "device"]
    problems = [row[1:] for row in rows if row[0] == "problem"]
    verified = [row[1:] for row in rows if row[0] == "verified"]
    if (len(devices) != 1 or len(devices[0]) != 5 or devices[0][1].split(":", 1)[0] != TARGET
            or verified != [["packed", "external"]]):
        raise ValueError("Missing gfx90a device identity or K1 grouped verification")
    proof_position = next(i for i, row in enumerate(rows) if row[0] == "verified")
    if any(row[0] == "sample" for row in rows[:proof_position]):
        raise ValueError("Grouped GEMM timing started before correctness passed")
    production = read_production(rows)
    if not all(production[field] for field in ("revision", "solution_name", "kernel_name")):
        raise ValueError("Missing the installed hipBLASLt grouped solution identity")
    if len(problems) != 3 or len({problem[0] for problem in problems if problem}) != 3:
        raise ValueError("Expected all three grouped GEMM records in the verification")
    device_fields = ("name", "target", "compute_units", "driver", "runtime")
    problem_fields = ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "stride_c", "stride_d",
                      "batch_stride_a", "batch_stride_b", "batch_stride_c", "batch_stride_d", "beta",
                      "workgroups")
    receipt = {"device": dict(zip(device_fields, devices[0], strict=True)),
               "problems": [dict(zip(problem_fields, row, strict=True)) for row in problems],
               "hipblaslt": production,
               "verified_routes": verified[0]}
    if timings := read_samples(rows, rounds, warmups):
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
    result = subprocess.run([exe, str(args.device), symbol, image, str(args.warmups), str(args.rounds)],
                            text=True, capture_output=True)
    log.write_text(result.stdout)
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"K1 comparison exited {result.returncode}")
    return read_receipt(result.stdout, args.rounds, args.warmups)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generator", type=path, required=True, help="generator-llvm-ordinary executable")
    parser.add_argument("--output", type=path, required=True, help="new directory for code object and check result")
    parser.add_argument("--rocm", type=path, default=path(os.environ.get("ROCM_PATH", "/opt/rocm")))
    parser.add_argument("--llvm-bin", type=path)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--device", type=int, default=0)
    parser.add_argument("--build-only", action="store_true", help="assemble and link K1 without using a GPU")
    parser.add_argument("--rounds", type=int, default=0,
                        help="optionally time at least three interleaved rounds after correctness passes")
    parser.add_argument("--warmups", type=int, default=5, help="warmup dispatches per profile when timing")
    args = parser.parse_args()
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
        parser.exit(1, f"gfx90a K1 build failed. {error}\n")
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
        parser.exit(1, f"gfx90a K1 verification failed. {receipt['error']}\n")
    index = receipt["hipblaslt"]["algorithm_index"]
    print(f"K1 packed and external grouped outputs match installed hipBLASLt (algo {index}) and CPU GEMM.")
    if timings := receipt.get("timings"):
        for profile, data in timings["device_us"].items():
            delta = timings["paired_change_percent_vs_hipblaslt"].get(profile)
            comparison = f" ({delta['median']:+.2f}% paired vs hipBLASLt)" if delta else ""
            print(f"{profile:9s} {data['median']:9.3f} µs per grouped dispatch{comparison}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
