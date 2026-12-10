# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Exercise separate tuning callbacks and compile one resolved K0 on CPU."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("python-source", "logic", "generator", "helper", "clang", "readobj", "receipt"):
        parser.add_argument("--" + arg, type=lambda value: Path(value).absolute(), required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.python_source))
    from tensilelite.tuning_consumers import select_candidate, compile_on_demand

    tested = []

    def benchmark(settings):
        tested.append(settings)
        return {"first": 8.0, "invalid-time": float("nan"), "winner": 4.0, "tie": 4.0}[settings]

    candidates = ("first", "invalid", "invalid-time", "winner", "tie")
    assert select_candidate(candidates, lambda value: None if value == "invalid" else value, benchmark) == ("winner", 4.0)
    assert tested == ["first", "invalid-time", "winner", "tie"]
    assert "tensilelite.code_object_build" not in sys.modules and "rocisa" not in sys.modules

    from tensilelite.code_object_build import BuildRequest, CodeObject, CommandLineCodeObjectBuilder

    sys.path.insert(0, str(Path(__file__).with_name("logic-settings")))
    from logic_settings import Capabilities, read_logic, resolve_settings

    assert sha256(args.logic.read_bytes()).hexdigest() == "227c5e1de449559157d23a57987307dd77f5711a3f21b6c16b3d48344896940e"
    helper = CodeObject(args.helper.name, args.helper.read_bytes())
    stages = []

    def validate(path):
        stages.append("validate")
        if path != args.logic:
            return None
        return resolve_settings(read_logic(path), {"WavefrontSize": -1, "GlobalSplitU": 1},
                                Capabilities("gfx950", (64,)))

    def generate(settings):
        stages.append("generate")
        assert (settings.workgroup, settings.wavefront_size, settings.global_split_u) == ((32, 8, 1), 64, 1)
        with TemporaryDirectory(prefix="tensile-on-demand-") as out:
            source = Path(out) / "kernel.s"
            subprocess.run([args.generator, "--emit-config", "product-k0", "--output", source], check=True)
            return BuildRequest(source.read_bytes(), "gfx950", settings.wavefront_size, "4", None, helper)

    builder = CommandLineCodeObjectBuilder(args.clang)

    def build(request):
        stages.append("build")
        return builder.build(request)

    result = compile_on_demand(args.logic, validate, generate, build)
    assert stages == ["validate", "generate", "build"]
    assert not result.diagnostics and len(result.artifacts) == 2
    kernel, conversion = result.artifacts
    digest = sha256(kernel.data).hexdigest()
    assert digest == "bcec1ddaa0316b7519494eafc15b200e818f75c3bf12bf29474cec26434202a2"
    assert conversion == helper
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    path = args.receipt.with_name(kernel.name)
    path.write_bytes(kernel.data)
    report = subprocess.run([args.readobj, "--file-header", "--symbols", path], check=True, capture_output=True).stdout
    assert b"EF_AMDGPU_MACH_AMDGCN_GFX950" in report and b"Cijk_Alik_Bjlk_HSS_BH_Bias" in report
    args.receipt.write_text(json.dumps({"timed": tested, "sequence": stages, "code_object_sha256": digest,
                                        "helper_sha256": sha256(helper.data).hexdigest()}, indent=2) + "\n")
    print(f"Independent tuning and compiled gfx950 code object verified: {args.receipt}")


if __name__ == "__main__":
    main()
