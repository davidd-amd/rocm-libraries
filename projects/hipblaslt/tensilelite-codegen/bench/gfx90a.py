# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Build scalar and wide K0 code objects and compare them on gfx90a."""

import argparse
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys

BENCH = Path(__file__).resolve().parent
SOURCE = BENCH.parent
TARGET = "gfx90a"
PROFILES = ("scalar", "wide", "scalar-repeat")

sys.path.insert(0, str(SOURCE))
from test_k0_composition import metadata_contract
from test_llvm_ordinary_kernel import kernel_descriptor


def checked(*command):
    subprocess.run(command, check=True)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def inspect_image(llvm, image, reference):
    info = subprocess.check_output([
        llvm / "llvm-readobj", "--file-headers", "--notes", "--dyn-symbols",
        "--hex-dump=.rodata", image,
    ], text=True)
    if "SharedObject" not in info or "EF_AMDGPU_MACH_AMDGCN_GFX90A" not in info:
        raise ValueError(f"{image.name} is missing the linked gfx90a ELF target")
    actual = metadata_contract(info)
    fields = ("name", "symbol", "kernarg_segment_size", "kernarg_segment_align",
              "max_flat_workgroup_size", "wavefront_size")
    if (actual["args"] != reference["args"] or actual["version"] != reference["version"]
            or any(actual["kernel"][key] != reference["kernel"][key] for key in fields)):
        raise ValueError(f"{image.name} differs from the original K0 launch layout")
    descriptor = kernel_descriptor(info)
    if (descriptor["arguments"], descriptor["preload_length"], descriptor["preload_offset"]) != (176, 10, 0):
        raise ValueError(f"{image.name} has an unexpected gfx90a kernel descriptor")
    symbol = actual["kernel"]["name"]
    exports = info.partition("DynamicSymbols [")[2].partition("\n]")[0]
    if any(f"Name: {entry} (" not in exports for entry in (symbol, symbol + ".kd")):
        raise ValueError(f"{image.name} is missing its kernel or descriptor export")


def build(args):
    llvm = args.llvm_bin or args.rocm / "lib/llvm/bin"
    config = args.llvm_config or llvm / "llvm-config"
    for tool in (config, *(llvm / name for name in ("clang++", "llvm-mc", "llvm-readobj", "ld.lld"))):
        if not os.access(tool, os.X_OK):
            raise ValueError(f"Missing ROCm LLVM SDK tool {tool}. Use --llvm-bin or --llvm-config.")
    version = subprocess.check_output([config, "--version"], text=True).strip()
    reference = metadata_contract((SOURCE / "tests/fixtures/k0.s").read_text())
    args.output.mkdir(parents=True)
    request = BENCH / "k0-prefetch2.yaml"
    manifest = {"target": TARGET, "prefetch": 2, "llvm": version, "request_sha256": digest(request),
                "symbol": reference["kernel"]["name"], "profiles": {}}
    for name, wide in (("scalar", False), ("wide", True)):
        tree = (args.build_dir or args.output / "build") / name
        checked("cmake", "-S", SOURCE, "-B", tree,
                "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
                f"-DCMAKE_CXX_COMPILER={args.compiler}",
                "-DTL_ENABLE_LLVM_ORDINARY=ON", "-DTL_ENABLE_LLVM_LDS_PILOT=ON",
                "-DTL_ENABLE_LLVM_LTO=ON", f"-DTL_LLVM_CONFIG={config}",
                f"-DTL_LLVM_DEVICE_CLANG={llvm / 'clang++'}",
                f"-DTL_ENABLE_LLVM_K0_WIDE_STAGING={'ON' if wide else 'OFF'}")
        checked("cmake", "--build", tree, "--target", "generator-llvm-ordinary", "--parallel", str(args.jobs))
        assembly, obj, image = (args.output / f"{name}.{ext}" for ext in ("s", "o", "hsaco"))
        checked(tree / "generator-llvm-ordinary", "--emit-k0-yaml", request,
                "--target", TARGET, "--output", assembly)
        if bool(re.search(r"(?m)^\s*ds_write_b64\s", assembly.read_text())) != wide:
            raise ValueError(f"{name} has an unexpected LDS staging width")
        checked(llvm / "llvm-mc", "-triple=amdgcn-amd-amdhsa", f"-mcpu={TARGET}",
                "-filetype=obj", assembly, "-o", obj)
        checked(llvm / "ld.lld", "-shared", "--no-undefined", obj, "-o", image)
        inspect_image(llvm, image, reference)
        manifest["profiles"][name] = {"file": image.name, "sha256": digest(image),
                                      "assembly_sha256": digest(assembly)}
    (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Built and checked {args.output}/{{scalar,wide}}.hsaco for gfx90a")


def distribution(values):
    lower, upper = statistics.quantiles(values, n=4, method="inclusive")[::2]
    return {"median": statistics.median(values), "p25": lower, "p75": upper}


def read_verified(text, image_count):
    rows = [line.split("\t") for line in text.splitlines()]
    device = [row[1:] for row in rows if row[0] == "device"]
    problem = [row[1:] for row in rows if row[0] == "problem"]
    verified = [row[1:] for row in rows if row[0] == "verified"]
    if (len(device) != 1 or len(device[0]) != 5 or device[0][1].split(":", 1)[0] != TARGET
            or len(problem) != 1 or verified != [[str(image_count)]]):
        raise ValueError("Missing gfx90a device identity, workload, or output verification")
    device_fields = ("name", "target", "compute_units", "driver", "runtime")
    problem_fields = ("name", "m", "n", "k", "batches", "stride_a", "stride_b", "beta",
                      "a_base_offset_bytes", "b_base_offset_bytes", "workgroups")
    return rows, {"device": dict(zip(device_fields, device[0], strict=True)),
                  "problem": dict(zip(problem_fields, problem[0], strict=True))}


def parse_samples(text, rounds):
    rows, result = read_verified(text, len(PROFILES))
    samples, positions = {}, set()
    for _, round_number, position, name, gpu, host in (row for row in rows if row[0] == "sample"):
        key = int(round_number), name
        place = int(round_number), int(position)
        times = float(gpu), float(host)
        if key in samples or place in positions or any(not math.isfinite(x) or x < 0 for x in times):
            raise ValueError("Duplicate or invalid timing sample")
        samples[key] = times
        positions.add(place)
    if (set(samples) != {(n, name) for n in range(rounds) for name in PROFILES}
            or positions != {(n, p) for n in range(rounds) for p in range(len(PROFILES))}):
        raise ValueError("Expected every profile in every timing round")
    reference = [samples[n, "scalar"][0] for n in range(rounds)]
    timings = {}
    for name in PROFILES:
        gpu, host = zip(*(samples[n, name] for n in range(rounds)))
        delta = ([100 * (x / y - 1) for x, y in zip(gpu, reference, strict=True)]
                 if all(gpu) and all(reference) else None)
        timings[name] = {"device_us": distribution(gpu), "launch_and_sync_us": distribution(host),
                         "paired_change_percent": distribution(delta) if delta else None}
    result["timings"] = timings
    return result


def describe(result):
    timings = result["timings"]
    scalar, wide = (timings[name]["device_us"]["median"] for name in ("scalar", "wide"))
    change = timings["wide"]["paired_change_percent"]
    control = timings["scalar-repeat"]["paired_change_percent"]
    if change is None or control is None:
        return f"{scalar:9.3f} {wide:9.3f}       n/a    timer resolution"
    decision = "inconclusive"
    if change["p75"] < min(0, control["p25"]):
        decision = "wide faster in this run"
    if change["p25"] > max(0, control["p75"]):
        decision = "wide slower in this run"
    return f"{scalar:9.3f} {wide:9.3f} {change['median']:+8.2f}%    {decision}"


def capture_case(exe, device, symbol, case, modules, log_path, *, warmups=0, rounds=0):
    module_args = [value for pair in modules.items() for value in pair]
    with log_path.open("w") as log:
        proc = subprocess.run([exe, str(device), str(warmups), str(rounds), case, symbol, *module_args],
                              text=True, stdout=log, stderr=subprocess.PIPE)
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


def verify_all(args, exe, symbol, modules, cases, manifest_hash):
    report = {"manifest_sha256": manifest_hash, "verified": {}, "failures": {}}
    for case in cases:
        try:
            text = capture_case(exe, args.device, symbol, case, modules, args.output / f"{case}.check.tsv")
            rows, data = read_verified(text, len(modules))
            if any(row[0] == "sample" for row in rows):
                raise ValueError("Unexpected timing sample during correctness checks")
            data["hipblaslt"] = read_production(rows)
            report["verified"][case] = data
            index = data["hipblaslt"]["algorithm_index"]
            print(f"{case:18s} scalar and wide match hipBLASLt (algo {index}) and CPU", flush=True)
        except ValueError as error:
            report["failures"][case] = str(error)
            print(f"{case:18s} fail  {error}", file=sys.stderr, flush=True)
            break
    (args.output / "verification.json").write_text(json.dumps(report, indent=2) + "\n")
    return bool(report["failures"])


def library_directory(rocm, name):
    for part in ("lib", "lib64"):
        directory = rocm / part
        if (directory / f"lib{name}.so").is_file():
            return directory
    raise ValueError(f"Missing lib{name}.so under {rocm}. Use the installed ROCm development libraries.")


def run_benchmark(args):
    manifest = json.loads(args.manifest.read_text())
    if manifest["target"] != TARGET or manifest["prefetch"] != 2:
        raise ValueError("Expected the gfx90a benchmark manifest from the build command")
    modules = {}
    for name in ("scalar", "wide"):
        item = manifest["profiles"][name]
        image = args.manifest.parent / item["file"]
        if digest(image) != item["sha256"]:
            raise ValueError(f"Code-object hash mismatch for {name}")
        modules[name] = image
    link = []
    for library in dict.fromkeys(library_directory(args.rocm, name) for name in ("hipblaslt", "amdhip64")):
        link.extend(("-L", library, f"-Wl,-rpath,{library}"))
    args.output.mkdir(parents=True)
    exe = args.output / "k0-bench"
    checked(args.compiler, "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
            "-D__HIP_PLATFORM_AMD__", "-isystem", args.rocm / "include", BENCH / "k0-bench.cpp",
            *link, "-lhipblaslt", "-lamdhip64", "-o", exe)
    supported = subprocess.check_output([exe, "--list"], text=True).splitlines()
    if not supported:
        raise ValueError("The GPU runner listed no workloads")
    cases = list(dict.fromkeys(args.case or supported)) if args.action == "run" else supported
    if unknown := set(cases) - set(supported):
        raise ValueError(f"Unknown workloads {sorted(unknown)}")
    manifest_hash = digest(args.manifest)
    if verify_all(args, exe, manifest["symbol"], modules, supported, manifest_hash):
        return True
    if args.action == "verify":
        return False

    modules["scalar-repeat"] = modules["scalar"]
    results = {"manifest_sha256": manifest_hash, "rounds": args.rounds, "warmups": args.warmups,
               "results": {}, "failures": {}}
    for case in cases:
        try:
            text = capture_case(exe, args.device, manifest["symbol"], case, modules, args.output / f"{case}.tsv",
                                warmups=args.warmups, rounds=args.rounds)
            results["results"][case] = parse_samples(text, args.rounds)
        except ValueError as error:
            results["failures"][case] = str(error)
            print(f"{case:18s} fail  {error}", file=sys.stderr, flush=True)
        (args.output / "results.json").write_text(json.dumps(results, indent=2) + "\n")
        if results["failures"]:
            return True
    print(f"{'workload':18s} {'check':5s} {'scalar us':>9s} {'wide us':>9s} {'paired %':>9s}    signal", flush=True)
    for case, result in results["results"].items():
        print(f"{case:18s} pass  {describe(result)}", flush=True)
    return False


def path(value):
    return Path(value).expanduser().resolve()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    prepare = commands.add_parser("build", help="compile both ahead-of-time variants and verify their ELF")
    verify = commands.add_parser("verify", help="check LLVM outputs against the installed hipBLASLt and CPU")
    benchmark = commands.add_parser("run", help="verify the workload suite before any GPU timing")
    for command in (prepare, verify, benchmark):
        command.add_argument("--rocm", type=path, default=path(os.environ.get("ROCM_PATH", "/opt/rocm")))
        command.add_argument("--compiler", default=os.environ.get("CXX", "c++"))
        command.add_argument("--output", type=path, required=True)
    prepare.add_argument("--llvm-bin", type=path)
    prepare.add_argument("--llvm-config", type=path)
    prepare.add_argument("--build-dir", type=path)
    prepare.add_argument("--jobs", type=int, default=4)
    for command in (verify, benchmark):
        command.add_argument("--manifest", type=path, required=True)
        command.add_argument("--device", type=int, default=0)
    benchmark.add_argument("--warmups", type=int, default=5)
    benchmark.add_argument("--rounds", type=int, default=31)
    benchmark.add_argument("--case", action="append")
    args = parser.parse_args()
    try:
        if args.action == "build":
            if args.jobs < 1:
                parser.error("--jobs must be positive")
            build(args)
        else:
            if args.device < 0:
                parser.error("use a nonnegative device index")
            if args.action == "run" and (args.rounds < 2 or args.warmups < 0):
                parser.error("use at least two rounds and a nonnegative warmup count")
            raise SystemExit(run_benchmark(args))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"gfx90a K0 benchmark failed. {error}\n")


if __name__ == "__main__":
    main()
