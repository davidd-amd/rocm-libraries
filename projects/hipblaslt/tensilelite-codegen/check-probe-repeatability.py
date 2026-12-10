# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


REQUESTS = ("compute", "batched-compute")


def sha(path):
    return sha256(path.read_bytes()).hexdigest()


def artifact_manifest(root):
    manifest = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            entry = {"type": "symlink", "target": os.readlink(path)}
        elif path.is_file():
            entry = {"bytes": path.stat().st_size, "sha256": sha(path)}
        elif path.is_dir():
            continue
        else:
            entry = {"type": "unexpected filesystem entry"}
        manifest[path.relative_to(root).as_posix()] = entry
    return manifest


def identify(path):
    path = path.resolve(strict=True)
    return {"path": str(path), "sha256": sha(path)}


def run(argv, cwd, receipt, output_stem=None):
    argv = [str(arg) for arg in argv]
    command = {"argv": argv, "cwd": str(cwd)}
    receipt["commands"].append(command)
    result = subprocess.run(argv, cwd=cwd, capture_output=True, timeout=60)
    command["exit_code"] = result.returncode
    if output_stem is None:
        command["stdout"] = result.stdout.decode(errors="replace")
        command["stderr"] = result.stderr.decode(errors="replace")
    else:
        for stream in ("stdout", "stderr"):
            output = cwd / f"{output_stem}.{stream}"
            with output.open("xb") as log:
                log.write(getattr(result, stream))
            command[stream] = str(output)
    return result


def check_run(result):
    if result.returncode:
        raise RuntimeError(
            f"{result.args!r} exited {result.returncode}: "
            f"{result.stderr.decode(errors='replace').strip()}"
        )


def generate_batch(options, round_dir, requests, receipt):
    round_dir.mkdir()
    for mode in requests:
        cwd = round_dir / f"{mode}-probe"
        cwd.mkdir()
        check_run(
            run(
                [options.generator, f"--emit-{mode}-probe", "probe.s"],
                cwd,
                receipt,
                "generator",
            )
        )
        if options.assembler:
            check_run(
                run(
                    [
                        options.assembler,
                        "-triple=amdgcn-amd-amdhsa",
                        "-mcpu=gfx950",
                        "-filetype=obj",
                        "probe.s",
                        "-o",
                        "probe.o",
                    ],
                    cwd,
                    receipt,
                    "assembler",
                )
            )


def check_pinned_hashes(options, artifacts, receipt):
    expected = {}
    suffixes = ("s", "o") if options.assembler else ("s",)
    filenames = {
        f"{mode}-probe/probe.{suffix}" for mode in REQUESTS for suffix in suffixes
    }
    for line in options.reference_hashes.read_text(encoding="utf-8").splitlines():
        digest, name = line.split(maxsplit=1)
        if name in filenames:
            if name in expected:
                raise RuntimeError(f"Duplicate pinned hash: {name}")
            expected[name] = digest
    receipt["reference"]["expected_sha256"] = expected
    if set(expected) != filenames:
        raise RuntimeError("Pinned TL-20 manifest is missing a compute probe hash")
    for name, digest in expected.items():
        actual = artifacts.get(name, {}).get("sha256")
        if actual != digest:
            raise RuntimeError(f"Pinned TL-20 hash for {name}: expected {digest}, actual {actual}")


def check_negative_cases(options, evidence, accepted, receipt):
    path = "compute-probe/probe.s"
    renamed = "compute-probe/renamed-probe.s"
    added = "0-unexpected.dat"
    cases = {
        "changed-byte": f'changed artifact "{path}" at byte 0: expected 0x2e, actual 0x23\n',
        "missing-file": f'missing artifact "{path}"\n',
        "added-file": f'added artifact "{added}"\n',
        "renamed-file": f'missing artifact "{path}"\n',
    }
    original = artifact_manifest(accepted)
    receipt["negative_cases"] = []
    for name, diagnostic in cases.items():
        candidate = evidence / "mutations" / name
        shutil.copytree(accepted, candidate)
        mutation = candidate / path
        if name == "changed-byte":
            original_bytes = mutation.read_bytes()
            if not original_bytes.startswith(b".amdgcn_target"):
                raise RuntimeError("Expected the pinned target directive at byte zero")
            mutation.write_bytes(b"#" + original_bytes[1:])
        elif name == "missing-file":
            mutation.unlink()
        elif name == "added-file":
            (candidate / added).touch()
        else:
            mutation.rename(candidate / renamed)
        result = run([options.comparator, accepted, candidate], evidence, receipt)
        matched = result.returncode == 1 and result.stderr == diagnostic.encode()
        receipt["negative_cases"].append(
            {
                "case": name,
                "candidate": str(candidate),
                "artifact": str(candidate / (added if name == "added-file" else path)),
                "manifest": artifact_manifest(candidate),
                "expected_diagnostic": diagnostic.rstrip(),
                "actual_diagnostic": result.stderr.decode(errors="replace").rstrip(),
                "exit_code": result.returncode,
                "rejected_as_expected": matched,
                "eligible_for_acceptance": False,
            }
        )
        if not matched or result.stdout:
            raise RuntimeError(
                f"{name}: expected a mismatch and {diagnostic!r}, "
                f"got {result.returncode} and {result.stderr!r}"
            )
    if artifact_manifest(accepted) != original:
        raise RuntimeError("The accepted baseline changed during candidate mutations")
    receipt["reference"]["accepted_files_preserved"] = True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--generator", type=Path, required=True)
    parser.add_argument("--comparator", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--reference-hashes", type=Path)
    parser.add_argument("--reference-revision", required=True)
    parser.add_argument("--scaffold-request", help="Compare a mapped fixture's complete probe across runs")
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--compiler-id", required=True)
    parser.add_argument("--compiler-version", required=True)
    parser.add_argument("--assembler", type=Path)
    options = parser.parse_args()
    if bool(options.scaffold_request) == bool(options.reference_hashes):
        parser.error("provide either --reference-hashes or --scaffold-request")
    requests = (options.scaffold_request,) if options.scaffold_request else REQUESTS
    options.output_dir.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=options.output_dir.resolve()))
    receipt = {
        "format": 1,
        "check": "probe-repeatability",
        "status": "failed",
        "reference": {"revision": options.reference_revision},
        "requests": list(requests),
        "commands": [],
        "fresh_runs": [],
        "cache": "The standalone probe builder and assembler have no persistent cache.",
    }
    try:
        os.environ["LC_ALL"] = "C"
        receipt["environment"] = {"LC_ALL": "C"}
        for name in ("generator", "comparator", "compiler", "assembler", "reference_hashes"):
            path = getattr(options, name)
            if path is not None:
                setattr(options, name, path.resolve(strict=True))
        receipt["tools"] = {
            "generator": identify(options.generator),
            "comparator": identify(options.comparator),
            "python": identify(Path(sys.executable)),
            "compiler": {
                **identify(options.compiler),
                "id": options.compiler_id,
                "version": options.compiler_version,
            },
            "assembler": identify(options.assembler) if options.assembler else None,
        }
        if options.reference_hashes:
            receipt["reference"]["hash_manifest"] = identify(options.reference_hashes)
        else:
            receipt["reference"]["scaffold_baseline"] = "First fresh run; owned spans are verified separately."
        for index in range(3):
            round_dir = evidence / f"fresh-{index + 1}"
            order = requests if index != 1 else requests[::-1]
            round_record = {"directory": str(round_dir), "request_order": list(order)}
            receipt["fresh_runs"].append(round_record)
            try:
                generate_batch(options, round_dir, order, receipt)
            finally:
                round_record["manifest"] = artifact_manifest(round_dir)
            if index == 0:
                accepted = round_dir
                if options.reference_hashes:
                    check_pinned_hashes(options, round_record["manifest"], receipt)
            # Scan the entire tree, including the baseline, with the same comparator.
            # A newly added artifact, including a non-regular entry, is an error.
            check_run(run([options.comparator, accepted, round_dir], evidence, receipt))

        if options.reference_hashes:
            check_negative_cases(options, evidence, accepted, receipt)
        receipt["status"] = "passed"
        print(
            f"{', '.join(requests)}: artifacts match across three fresh runs. "
            f"Receipt: {evidence / 'receipt.json'}"
        )
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        receipt["error"] = str(error)
        print(f"{error}\nPreserved evidence: {evidence}", file=sys.stderr)
    finally:
        (evidence / "receipt.json").write_text(
            json.dumps(receipt, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
    return 0 if receipt["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
