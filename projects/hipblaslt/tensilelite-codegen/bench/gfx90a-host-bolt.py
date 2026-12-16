# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Train BOLT, verify gfx90a assembly and time both host generators."""

import argparse
import csv
import os
from pathlib import Path
import resource
import statistics
import subprocess
import sys
from tempfile import mkdtemp

SOURCE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SOURCE))

from artifact_compare import require_equal_bytes
from test_llvm_k0_yaml_prefetch import K0_YAML


def companion_build(args):
    build = args.lto_off_build
    cache = dict(line.split("=", 1) for line in (build / "CMakeCache.txt").read_text().splitlines()
                 if line and not line.startswith(("//", "#")) and "=" in line)
    if (cache.get("TL_ENABLE_LLVM_LTO:BOOL", "").upper() not in {"OFF", "FALSE", "NO", "N", "0"}
            or cache.get("TL_ENABLE_HOST_BOLT:BOOL", "").upper() not in {"ON", "TRUE", "YES", "Y", "1"}):
        raise ValueError(f"{build} must enable TL_ENABLE_HOST_BOLT and disable TL_ENABLE_LLVM_LTO")
    source, stock, adapter = (build / f"bolt-lto-off-{args.config}.txt").read_text().splitlines()
    if Path(source).resolve() != SOURCE or Path(adapter).resolve() == args.adapter_on.resolve():
        raise ValueError("Use two builds from the same codegen source directory")
    command = [args.cmake, "--build", build]
    if args.config:
        command.extend(("--config", args.config))
    # The Python process does not forward the parent make jobserver's file descriptors.
    env = {key: value for key, value in os.environ.items() if key not in ("MAKEFLAGS", "MFLAGS")}
    subprocess.run([*command, "--target", "generator-llvm-ordinary", "generator-llvm-wait-pass-through"],
                   check=True, env=env)
    return Path(stock), Path(adapter)


def run_logged(command, log, **kwargs):
    with log.open("w") as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT, **kwargs)
    if result.returncode:
        raise ValueError(f"{command[0]} exited with status {result.returncode}. See {log}")


def train(args, adapter, work, native):
    instrumented = work / "instrumented"
    profile = work / "training.fdata"
    run_logged([args.bolt, adapter, "-instrument", f"-instrumentation-file={profile}",
                "-o", instrumented], work / "instrument.log", cwd=work)
    profiles = []
    for kernel in ("k0", "k1"):
        run_logged([instrumented, "--emit-config", kernel, "--target", "gfx90a",
                    "--output", work / f"training-{kernel}.s"], work / f"training-{kernel}.log",
                   env=native, cwd=work)
        saved = work / f"training-{kernel}.fdata"
        profile.rename(saved)
        profiles.append(saved)
    merged = work / "merged.fdata"
    with merged.open("w") as output:
        subprocess.run([args.merge_fdata, *profiles], check=True, stdout=output)
    instrumented.unlink()
    return merged


def verify(args, stock, optimized, work, requests, native):
    checker = [sys.executable, "-B", SOURCE / "test_llvm_k0_wait_pass_through.py", "--native",
               "--stock", stock, "--adapter", optimized, "--llvm-mc", args.llvm_mc,
               "--llvm-readobj", args.llvm_readobj, "--reference"]
    subprocess.run([*checker, SOURCE / "tests/fixtures/k0.s"], check=True)
    subprocess.run([*checker, SOURCE / "tests/fixtures/k1/kernel.s", "--k1"], check=True)
    for name, request in requests.items():
        images = []
        for role, generator in (("stock", stock), ("bolt", optimized)):
            prefix = work / f"{name}-{role}"
            asm = prefix.with_suffix(".s")
            obj = prefix.with_suffix(".o")
            image = prefix.with_suffix(".hsaco")
            subprocess.run([generator, *request, "--target", "gfx90a", "--output", asm],
                           check=True, env=native)
            subprocess.run([args.llvm_mc, "-triple=amdgcn-amd-amdhsa", "-mcpu=gfx90a",
                            "-filetype=obj", asm, "-o", obj], check=True)
            subprocess.run([args.lld, "-shared", "--no-undefined", obj, "-o", image], check=True)
            images.append(image.read_bytes())
        require_equal_bytes(*images, f"{work.name} {name} linked HSACO")
    print(f"{work.name}: full assembly, ELF and linked HSACO matched stock LLVM", flush=True)


def child_cpu_ms():
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return 1000 * (usage.ru_utime + usage.ru_stime)


def benchmark(args, builds, requests, work, native):
    with (work / "timings.tsv").open("w") as output:
        writer = csv.writer(output, delimiter="\t", lineterminator="\n")
        writer.writerow(("device_lto", "request", "round", "baseline_cpu_ms", "bolt_cpu_ms"))
        for label, baseline, optimized in builds:
            case_dir = optimized.parent
            for name, request in requests.items():
                expected = (case_dir / f"{name}-stock.s").read_bytes()
                assembly = case_dir / "timed.s"
                command = [*request, "--target", "gfx90a", "--output", assembly]
                samples = []
                for trial in range(args.rounds + 4):
                    order = (baseline, optimized) if trial % 2 == 0 else (optimized, baseline)
                    cpu = {}
                    for executable in order:
                        before = child_cpu_ms()
                        subprocess.run([executable, *command], check=True, env=native,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        cpu[executable] = child_cpu_ms() - before
                        require_equal_bytes(expected, assembly.read_bytes(), f"{label} {name} timed assembly")
                        assembly.unlink()
                    if trial >= 4:
                        samples.append((cpu[baseline], cpu[optimized]))
                        writer.writerow((label, name, trial - 3, *(f"{x:.3f}" for x in samples[-1])))
                baseline_ms, bolt_ms = map(statistics.median, zip(*samples))
                reduction = statistics.median(100 * (1 - new / old) for old, new in samples)
                print(f"{label} {name}: {baseline_ms:.2f} ms -> {bolt_ms:.2f} ms ({reduction:+.1f}% reduction)",
                      flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cmake", "lto-off-build", "stock-on", "adapter-on", "bolt", "merge-fdata",
                 "llvm-mc", "llvm-readobj", "lld", "output"):
        parser.add_argument(f"--{name}", type=lambda path: Path(path).absolute(), required=True)
    parser.add_argument("--config", default="")
    parser.add_argument("--rounds", type=int, required=True)
    args = parser.parse_args()
    if args.rounds < 2:
        parser.error("--rounds must be at least 2")
    try:
        stock_off, adapter_off = companion_build(args)
        args.output.mkdir(parents=True, exist_ok=True)
        work = Path(mkdtemp(prefix="run-", dir=args.output))
        print(f"BOLT artifacts: {work}", flush=True)
        native = {key: value for key, value in os.environ.items()
                  if not key.startswith("TL_K0_")}
        native["TL_K0_NATIVE_WAIT_PASS"] = "1"
        profile = train(args, adapter_off, work, native)
        requests = {}
        for mode in range(3):
            name = f"k0-pgr{mode}"
            yaml = work / f"{name}.yaml"
            yaml.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
            requests[name] = ["--emit-k0-yaml", yaml]
        requests["k1"] = ["--emit-config", "k1"]
        builds = []
        for label, stock, adapter in (("lto-off", stock_off, adapter_off),
                                      ("lto-on", args.stock_on, args.adapter_on)):
            case_dir = work / label
            case_dir.mkdir()
            optimized = case_dir / "generator-bolt"
            run_logged([args.bolt, adapter, f"-data={profile}", "-reorder-blocks=ext-tsp",
                        "-reorder-functions=hfsort", "-split-functions", "-split-all-cold",
                        "-split-eh", "-o", optimized], case_dir / "bolt.log", cwd=case_dir)
            verify(args, stock, optimized, case_dir, requests, native)
            builds.append((label, adapter, optimized))
        benchmark(args, builds, requests, work, native)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"gfx90a BOLT workflow failed. {error}\n")


if __name__ == "__main__":
    main()
