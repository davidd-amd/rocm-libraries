# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the gfx950 command-line build contract with pinned CPU artifacts."""

import argparse
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def sha(data):
    return sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("python-source", "source", "helper", "clang", "readobj", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.python_source.resolve()))
    from tensilelite.code_object_build import (
        BuildRequest, CodeObject, CommandLineCodeObjectBuilder,
    )

    text, helper = args.source.read_bytes(), args.helper.read_bytes()
    assert sha(text) == "f0d63e7a6b907304faa84ecff085deaf67e92edc878c3925abd237865e3f294d"
    assert sha(helper) == "71c573fa767d89c7c6003bc1daa47f272527dd4c0316292722867618b60d3982"
    requested = BuildRequest(text, "gfx950", 64, "4", None, CodeObject(args.helper.name, helper))
    builder = CommandLineCodeObjectBuilder(args.clang)
    result = builder.build(requested)
    assert not result.diagnostics, result.diagnostics
    assert [item.name for item in result.artifacts] == ["kernel.co", "Kernels.so-000-gfx950.hsaco"]
    assert result.artifacts[1] == requested.conversion_helper
    assert sha(result.artifacts[0].data) == "bcec1ddaa0316b7519494eafc15b200e818f75c3bf12bf29474cec26434202a2"
    args.output.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix="run-", dir=args.output.resolve()))
    artifacts = {}
    for item in result.artifacts:
        path = evidence / item.name
        path.write_bytes(item.data)
        report = subprocess.run([args.readobj, "--file-header", "--symbols", path], check=True, capture_output=True).stdout
        assert b"EF_AMDGPU_MACH_AMDGCN_GFX950" in report and b"Type: SharedObject" in report
        assert (b"Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW4" if item is result.artifacts[1]
                else b"Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs") in report
        (evidence / (item.name + ".readobj")).write_bytes(report)
        artifacts[item.name] = {"sha256": sha(item.data), "bytes": len(item.data)}

    negatives = {
        "missing-helper": builder.build(replace(requested, conversion_helper=None)),
        "invalid-assembly": builder.build(replace(requested, source=b".text\n  nonexistent_k0_opcode\n")),
        "missing-include": builder.build(replace(requested, source=b'.include "missing-k0-include.s"\n')),
    }
    for label, result in negatives.items():
        assert not result.artifacts and len(result.diagnostics) == 1, label
    assert "Missing K0 conversion helper dependency" in negatives["missing-helper"].diagnostics[0]
    assert "nonexistent_k0_opcode" in negatives["invalid-assembly"].diagnostics[0]
    assert "missing-k0-include.s" in negatives["missing-include"].diagnostics[0]
    receipt = {
        "source_sha256": sha(text),
        "artifacts": artifacts,
        "negative_diagnostics": {label: result.diagnostics[0] for label, result in negatives.items()},
    }
    (evidence / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(f"Verified the gfx950 GEMM and independent conversion artifact: {evidence / 'receipt.json'}")


if __name__ == "__main__":
    main()
