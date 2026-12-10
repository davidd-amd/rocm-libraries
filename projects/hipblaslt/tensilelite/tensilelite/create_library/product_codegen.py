# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""The admission and result boundary for the captured product K0 request."""

from enum import Enum
from hashlib import sha256
from pathlib import Path

KEY = "_product_codegen_admission"
UID = "0uTnqMhRiMlj"
BASENAME = "gfx950_Cijk_Alik_Bjlk_HSS_BH_Bias_AH_SAV.yaml"
DIGEST = "227c5e1de449559157d23a57987307dd77f5711a3f21b6c16b3d48344896940e"


class Admission(Enum):
    # This token is applied to the parsed solution, never read from logic YAML.
    K0 = "product-k0"


def matches_source(path):
    return sha256(Path(path).read_bytes()).hexdigest() == DIGEST


def source(paths, args, archs):
    if (
        not args.get("EnableNewCodegen")
        or "gfx950" not in archs
        or any(arch.startswith("gfx950:") for arch in archs)
        or args["CodeObjectVersion"] != "4"
        or any(args[k] for k in ("EnableMarker", "EmitMainloopTraceMarker", "EmitOccupancyProbe", "AsanBuild"))
    ):
        return None
    for path in paths:
        if Path(path).name == BASENAME and matches_source(path):
            return path
    return None


def generate(result_type, kernel, symbol, file_base, header, no_comments, compress=None):
    # Import only after admission; a missing or failing binding is a build
    # error for an admitted request. Off and all other requests use rocisa.
    from tensilelite_codegen_probe.worker import generate_product_for_worker

    return generate_product_for_worker(
        result_type, symbol, file_base, kernel._state.get("codeObjectFile"),
        header, no_comments=no_comments, compress_source=compress,
    )
