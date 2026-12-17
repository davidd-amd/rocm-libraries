# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Train, optimize and cache host BOLT executables."""

from hashlib import sha256
from pathlib import Path
from shutil import copy2
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic

from artifact_compare import sha256 as file_sha256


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
        run_logged([instrumented, "--emit-config", kernel, "--target", args.target,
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


ARTIFACTS = (Path("merged.fdata"), Path("lto-off/generator-bolt"), Path("lto-on/generator-bolt"))


def copy_artifacts(source, destination):
    for name in ARTIFACTS:
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        copy2(source / name, target)


def publish_cache(work, cache):
    # Stage the complete set on the same filesystem before making it visible.
    cache.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="stage-", dir=cache.parent) as staging:
        staged = Path(staging) / "artifacts"
        copy_artifacts(work, staged)
        try:
            staged.rename(cache)
        except OSError:
            if not all((cache / name).is_file() for name in ARTIFACTS):
                raise


def prepare_artifacts(args, builds, work, native):
    started = monotonic()
    cache = None
    if args.reuse_artifacts:
        inputs = [Path(__file__), args.bolt, args.merge_fdata, *(adapter for _, _, adapter in builds)]
        fingerprint = sha256((args.target + "".join(file_sha256(path) for path in inputs)).encode()).hexdigest()
        cache = args.output / "cache" / fingerprint
        if all((cache / name).is_file() for name in ARTIFACTS):
            copy_artifacts(cache, work)
            print(f"Reused verified BOLT artifacts in {monotonic() - started:.2f} s", flush=True)
            return None

    profile = train(args, builds[0][2], work, native)
    for label, _, adapter in builds:
        case_dir = work / label
        case_dir.mkdir()
        run_logged([args.bolt, adapter, f"-data={profile}", "-reorder-blocks=ext-tsp",
                    "-reorder-functions=hfsort", "-split-functions", "-split-all-cold",
                    "-split-eh", "-o", case_dir / "generator-bolt"],
                   case_dir / "bolt.log", cwd=case_dir)
    print(f"Trained and optimized both BOLT builds in {monotonic() - started:.2f} s", flush=True)
    return cache
