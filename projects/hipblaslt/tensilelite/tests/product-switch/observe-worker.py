# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare the complete worker result and inject one admitted native error."""

from hashlib import sha256
import json
from pathlib import Path
import sys

from tensilelite.create_library import run

mode, output_dir, *args = sys.argv[1:]
output_dir = Path(output_dir)
result_file = output_dir / "worker.json"
original = run.processKernelSource


def capture(*worker_args, **worker_kwargs):
    result = original(*worker_args, **worker_kwargs)
    record = result._asdict()
    record["src"] = {
        "worker_type": type(result.src).__name__,
        "bytes": len(result.src.encode("utf-8")),
        "sha256": sha256(result.src.encode("utf-8")).hexdigest(),
    }
    result_file.write_text(json.dumps(record, sort_keys=True, indent=2) + "\n")
    return result


def fail_native(symbol):
    raise RuntimeError("TL22_INJECTED_NATIVE_FAILURE")


def unexpected_incumbent(*_args, **_kwargs):
    raise AssertionError("INCUMBENT_MUST_NOT_RUN_FOR_ADMITTED_K0")


if mode in ("on", "error"):
    run.KernelWriterAssembly.getSourceFileString = unexpected_incumbent
if mode == "error":
    from tensilelite_codegen_probe import _probe

    _probe.generate_product = fail_native
run.processKernelSource = capture
status = run.main(args)
if mode in ("off", "near-miss") and "tensilelite_codegen_probe._probe" in sys.modules:
    raise AssertionError(f"Native binding unexpectedly loaded in {mode}")
raise SystemExit(status)
