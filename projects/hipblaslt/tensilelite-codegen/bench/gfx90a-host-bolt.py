# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Train BOLT, verify assembly and time both host generators."""

import argparse
import csv
import os
from pathlib import Path
from random import Random
import resource
from shutil import copyfile
import statistics
import subprocess
import sys
from tempfile import mkdtemp

SOURCE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SOURCE))
sys.path.insert(0, str(SOURCE / "bench"))

from artifact_compare import require_equal_bytes
from bolt_artifacts import prepare_artifacts, publish_cache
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
    targets = ["generator-llvm-ordinary", "generator-llvm-wait-pass-through"]
    if args.register_on:
        targets.append("llvm-register-analysis-overlays")
    subprocess.run([*command, "--target", *targets], check=True, env=env)
    return Path(stock), Path(adapter)


def assemble_and_link(args, assembly):
    obj = assembly.with_suffix(".o")
    hsaco = assembly.with_suffix(".hsaco")
    subprocess.run([args.llvm_mc, "-triple=amdgcn-amd-amdhsa", f"-mcpu={args.target}",
                    "-filetype=obj", assembly, "-o", obj], check=True)
    subprocess.run([args.lld, "-shared", "--no-undefined", obj, "-o", hsaco], check=True)
    return obj, hsaco


def capture_stock(args, stock, work, requests, native):
    work.mkdir()
    for name, request in requests.items():
        assembly = work / f"{name}-stock.s"
        repeat = work / f"{name}-stock-repeat.s"
        command = [stock, *request, "--target", args.target, "--output"]
        for path in (assembly, repeat):
            subprocess.run([*command, path], check=True, env=native)
        require_equal_bytes(assembly.read_bytes(), repeat.read_bytes(),
                            f"{work.name} {name} stock repeat assembly")
        assemble_and_link(args, assembly)


def verify(args, stock, optimized, work, requests, native, candidate_name="bolt", stock_work=None):
    fixtures = SOURCE / "tests/fixtures"
    if args.target == "gfx950":
        subprocess.run([sys.executable, "-B", SOURCE / "test_llvm_ordinary_kernel.py",
                        "--program", optimized, "--reference", fixtures / "k0.s",
                        "--control-reference", fixtures / "k0-16x16.s",
                        "--k1-reference", fixtures / "k1/kernel.s",
                        "--llvm-mc", args.llvm_mc, "--llvm-readobj", args.llvm_readobj,
                        "--lds-pilot", "--k0-wide-staging", "--k0-wide-operand", args.wide_operand],
                       check=True, env=native)
    else:
        checker = [sys.executable, "-B", SOURCE / "test_llvm_k0_wait_pass_through.py", "--native",
                   "--stock", stock, "--adapter", optimized, "--llvm-mc", args.llvm_mc,
                   "--llvm-readobj", args.llvm_readobj, "--reference"]
        subprocess.run([*checker, fixtures / "k0.s"], check=True)
        subprocess.run([*checker, fixtures / "k1/kernel.s", "--k1"], check=True)
    for name, request in requests.items():
        command = [*request, "--target", args.target, "--output"]
        stock_asm = work / f"{name}-stock.s"
        stock_obj = stock_asm.with_suffix(".o")
        stock_hsaco = stock_asm.with_suffix(".hsaco")
        if stock_work is None:
            subprocess.run([stock, *command, stock_asm], check=True, env=native)
            assemble_and_link(args, stock_asm)
        else:
            for artifact in (stock_asm, stock_obj, stock_hsaco):
                copyfile(stock_work / artifact.name, artifact)
        candidate_asm = work / f"{name}-{candidate_name}.s"
        subprocess.run([optimized, *command, candidate_asm], check=True, env=native)
        expected = stock_asm.read_bytes()
        require_equal_bytes(expected, candidate_asm.read_bytes(), f"{work.name} {name} assembly")

        repeated_asm = work / f"{name}-{candidate_name}-repeat.s"
        subprocess.run([optimized, *command, repeated_asm], check=True, env=native)
        require_equal_bytes(expected, repeated_asm.read_bytes(), f"{work.name} {name} repeat assembly")

        candidate_obj, candidate_hsaco = assemble_and_link(args, candidate_asm)
        require_equal_bytes(stock_obj.read_bytes(), candidate_obj.read_bytes(),
                            f"{work.name} {name} assembled ELF")
        require_equal_bytes(stock_hsaco.read_bytes(), candidate_hsaco.read_bytes(),
                            f"{work.name} {name} linked HSACO")
    print(f"{work.name}: repeatable assembly, ELF and linked HSACO matched stock LLVM for every request",
          flush=True)


def pin_timing_cpu():
    # Children inherit a single CPU for every sample, including both sides of a pair.
    cpu = min(os.sched_getaffinity(0))
    os.sched_setaffinity(0, {cpu})
    print(f"Timing CPU: {cpu}", flush=True)
    return cpu


def timing_siblings(cpu):
    path = Path(f"/sys/devices/system/cpu/cpu{cpu}/topology/thread_siblings_list")
    siblings = set()
    try:
        for item in path.read_text().strip().split(","):
            start, _, end = item.partition("-")
            siblings.update(range(int(start), int(end or start) + 1))
    except (OSError, ValueError):
        return ()
    return tuple(sorted(siblings - {cpu}))


def timing_cpu_ticks(cpus):
    requested = {f"cpu{cpu}": cpu for cpu in cpus}
    if not requested:
        return {}
    try:
        counts = {}
        with Path("/proc/stat").open() as source:
            for line in source:
                name, _, fields = line.partition(" ")
                if name in requested:
                    times = [int(field) for field in fields.split()[:8]]
                    if len(times) == 8:
                        # Guest time is already included in user and nice time.
                        counts[requested[name]] = (sum(times), times[3] + times[4])
        return counts
    except (OSError, ValueError):
        return {}


def timing_context_table(file):
    table = csv.writer(file, delimiter="\t", lineterminator="\n")
    table.writerow(("device_lto", "bolt", "request", "timing_cpu",
                    "sibling_cpu", "sibling_busy_ticks", "sibling_total_ticks"))
    return table


def record_timing_context(table, label, bolt, request, cpu, siblings, before):
    after = timing_cpu_ticks(siblings)
    if not siblings:
        table.writerow((label, bolt, request, cpu, "", "", ""))
    for sibling in siblings:
        busy = total = ""
        if sibling in before and sibling in after:
            elapsed = after[sibling][0] - before[sibling][0]
            idle = after[sibling][1] - before[sibling][1]
            if 0 <= idle <= elapsed:
                busy = elapsed - idle
                total = elapsed
        table.writerow((label, bolt, request, cpu, sibling, busy, total))


def child_cpu_ms():
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return 1000 * (usage.ru_utime + usage.ru_stime)


def time_generation(executable, command, assembly, expected, native, label):
    before = child_cpu_ms()
    subprocess.run([executable, *command], check=True, env=native,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    elapsed = child_cpu_ms() - before
    require_equal_bytes(expected, assembly.read_bytes(), label)
    assembly.unlink()
    return elapsed


def prepare_verified(args, builds, work, requests, native, stock_work=None):
    cache = prepare_artifacts(args, builds, work, native)
    timing_builds = []
    for label, stock, adapter in builds:
        case_dir = work / label
        optimized = case_dir / "generator-bolt"
        reference = stock_work / label if stock_work is not None else None
        verify(args, stock, optimized, case_dir, requests, native, stock_work=reference)
        timing_builds.append((label, adapter, optimized))
    if cache is not None:
        publish_cache(work, cache)
    return timing_builds


def benchmark(args, builds, requests, work, native):
    timing_cpu = pin_timing_cpu()
    siblings = timing_siblings(timing_cpu)
    with (work / "timings.tsv").open("w") as output, (work / "timing-context.tsv").open("w") as context:
        writer = csv.writer(output, delimiter="\t", lineterminator="\n")
        writer.writerow(("device_lto", "request", "round", "baseline_cpu_ms", "bolt_cpu_ms"))
        topology = timing_context_table(context)
        for label, baseline, optimized in builds:
            case_dir = optimized.parent
            for name, request in requests.items():
                expected = (case_dir / f"{name}-stock.s").read_bytes()
                assembly = case_dir / "timed.s"
                command = [*request, "--target", args.target, "--output", assembly]
                samples = []
                before = timing_cpu_ticks(siblings)
                for trial in range(args.rounds + 4):
                    order = (baseline, optimized) if trial % 2 == 0 else (optimized, baseline)
                    cpu = {}
                    for executable in order:
                        cpu[executable] = time_generation(executable, command, assembly, expected, native,
                                                          f"{label} {name} timed assembly")
                    if trial >= 4:
                        samples.append((cpu[baseline], cpu[optimized]))
                        writer.writerow((label, name, trial - 3, *(f"{x:.3f}" for x in samples[-1])))
                record_timing_context(topology, label, "paired", name, timing_cpu, siblings, before)
                context.flush()
                baseline_ms, bolt_ms = map(statistics.median, zip(*samples))
                reduction = statistics.median(100 * (1 - new / old) for old, new in samples)
                print(f"{label} {name}: {baseline_ms:.2f} ms -> {bolt_ms:.2f} ms ({reduction:+.1f}% reduction)",
                      flush=True)


REGISTER_VARIANTS = ("stock", "liveness", "both", "combined", "sparse-aliases")


def register_variants(args, stock_off, requests, work, native):
    manifest = args.lto_off_build / f"register-analysis-{args.config}.txt"
    source, *paths = manifest.read_text().splitlines()
    if Path(source).resolve() != SOURCE:
        raise ValueError("Use register analysis builds from the same codegen source directory")

    rebuilds = tuple(name for enabled, name in (
        (args.rebuild_live_interval, "rebuilt-live-interval"),
        (args.rebuild_value_tracking, "rebuilt-value-tracking"),
    ) if enabled)
    count = len(args.register_on) - len(rebuilds)
    variants = REGISTER_VARIANTS[:count] + rebuilds
    if not 3 <= count <= len(REGISTER_VARIANTS) or len(variants) != len(paths):
        raise ValueError("Configure the same register-analysis variants in both LTO builds")
    for kind, off, on in zip(variants, map(Path, paths), args.register_on, strict=True):
        expected = f"generator-llvm-register-{kind}"
        if off.stem != expected or on.stem != expected:
            raise ValueError("Configure the same register-analysis variants in both LTO builds")
    stock_work = work / "stock-reference"
    stock_work.mkdir()
    capture_stock(args, stock_off, stock_work / "lto-off", requests, native)
    capture_stock(args, args.stock_on, stock_work / "lto-on", requests, native)

    generators = {label: {} for label in ("lto-off", "lto-on")}
    for variant, off, on in zip(variants, map(Path, paths), args.register_on, strict=True):
        if off.resolve() == on.resolve():
            raise ValueError(f"Register variant {variant} must use different LTO-on and LTO-off builds")
        builds = (("lto-off", stock_off, off), ("lto-on", args.stock_on, on))
        variant_dir = work / variant
        variant_dir.mkdir()
        for label, stock, adapter in builds:
            plain_dir = variant_dir / f"{label}-plain"
            plain_dir.mkdir()
            verify(args, stock, adapter, plain_dir, requests, native,
                   candidate_name="overlay", stock_work=stock_work / label)
        for label, raw, optimized in prepare_verified(args, builds, variant_dir, requests, native, stock_work):
            generators[label]["off", variant] = raw
            generators[label]["on", variant] = optimized

    cpu = pin_timing_cpu()
    siblings = timing_siblings(cpu)
    rng = Random(114)
    with (work / "register-timings.tsv").open("w") as output, (work / "timing-context.tsv").open("w") as context:
        table = csv.writer(output, delimiter="\t", lineterminator="\n")
        table.writerow(("device_lto", "bolt", "request", "round", *variants))
        topology = timing_context_table(context)
        for label, executables in generators.items():
            for state in ("off", "on"):
                for name, request in requests.items():
                    expected = (stock_work / label / f"{name}-stock.s").read_bytes()
                    assembly = work / "register-timed.s"
                    command = [*request, "--target", args.target, "--output", assembly]
                    deltas = {variant: [] for variant in variants[1:]}
                    before = timing_cpu_ticks(siblings)
                    for trial in range(-4, args.rounds):
                        order = list(variants)
                        rng.shuffle(order)
                        times = {variant: time_generation(executables[state, variant], command, assembly,
                                                          expected, native, f"{label} {state} {name} {variant}")
                                 for variant in order}
                        if trial >= 0:
                            table.writerow((label, state, name, trial + 1,
                                            *(f"{times[variant]:.3f}" for variant in variants)))
                            for variant, differences in deltas.items():
                                differences.append(times[variant] - times["stock"])
                    record_timing_context(topology, label, state, name, cpu, siblings, before)
                    context.flush()
                    output.flush()
                    phase = f"{label}, BOLT {state}, {name}"
                    print(f"{phase}: " + ", ".join(f"{variant} {statistics.median(deltas[variant]):+.2f} ms"
                                                  for variant in variants[1:]), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cmake", "lto-off-build", "stock-on", "adapter-on", "bolt", "merge-fdata",
                 "llvm-mc", "llvm-readobj", "lld", "output"):
        parser.add_argument(f"--{name}", type=lambda path: Path(path).absolute(), required=True)
    parser.add_argument("--config", default="")
    parser.add_argument("--target", choices=("gfx90a", "gfx950"), default="gfx90a")
    parser.add_argument("--wide-operand", choices=("both", "a", "b"), default="both")
    parser.add_argument("--rounds", type=int, required=True)
    parser.add_argument("--reuse-artifacts", action="store_true")
    parser.add_argument("--rebuild-live-interval", action="store_true")
    parser.add_argument("--rebuild-value-tracking", action="store_true")
    parser.add_argument("--register-on", nargs="+", metavar="PROGRAM",
                        type=lambda path: Path(path).absolute())
    args = parser.parse_args()
    if args.rounds < 2:
        parser.error("--rounds must be at least 2")
    if args.rebuild_value_tracking and not args.rebuild_live_interval:
        parser.error("--rebuild-value-tracking requires --rebuild-live-interval")
    if args.rebuild_live_interval and not args.register_on:
        parser.error("--rebuild-live-interval requires --register-on")
    try:
        stock_off, adapter_off = companion_build(args)
        args.output.mkdir(parents=True, exist_ok=True)
        work = Path(mkdtemp(prefix="run-", dir=args.output))
        print(f"BOLT artifacts: {work}", flush=True)
        native = {key: value for key, value in os.environ.items()
                  if not key.startswith("TL_K0_")}
        if args.target == "gfx90a":
            native["TL_K0_NATIVE_WAIT_PASS"] = "1"
        requests = {}
        for mode in range(3):
            name = f"k0-pgr{mode}"
            yaml = work / f"{name}.yaml"
            yaml.write_text(K0_YAML.replace("PrefetchGlobalRead: 1", f"PrefetchGlobalRead: {mode}"))
            requests[name] = ["--emit-k0-yaml", yaml]
        requests["k1"] = ["--emit-config", "k1"]
        if args.register_on:
            register_variants(args, stock_off, requests, work, native)
        else:
            builds = (("lto-off", stock_off, adapter_off), ("lto-on", args.stock_on, args.adapter_on))
            timing_builds = prepare_verified(args, builds, work, requests, native)
            benchmark(args, timing_builds, requests, work, native)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{args.target} BOLT workflow failed. {error}\n")


if __name__ == "__main__":
    main()
