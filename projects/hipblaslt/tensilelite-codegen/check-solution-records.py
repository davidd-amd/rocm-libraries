# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Compare a writer's exported kernel record with the pinned product shard."""

import argparse
from dataclasses import replace
from hashlib import sha256
import json
from pathlib import Path
import sys
import zlib

import msgpack


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("python-source", "export", "shard", "object", "receipt"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0, str(args.python_source.resolve()))
    from tensilelite.solution_records import (
        Argument, CodeObjectReference, KernelInfo, add_entry, select,
    )

    generated = json.loads(args.export.read_bytes())
    assert generated["err"] == 0 and generated["isa"] == [9, 5, 0]
    custom = generated["customKernelDef"]
    info = KernelInfo(
        custom["name"], "gfx950", generated["wavefrontSize"],
        tuple(custom["macrotile"]), tuple(custom["threads"]), tuple(custom["grid"]),
        tuple(Argument(a["semantic"], a["type"], a.get("index", 0)) for a in custom["args"]),
        generated["ldsNumBytes"], custom["workspaceType"],
        (custom["workspaceSizePerElemC"], custom["workspaceSizePerElemBias"]),
        custom.get("uniformSummationOrder", False),
        generated["cuoccupancy"], generated["mathclk"], generated["pgr"],
    )
    library = []
    obj = CodeObjectReference(
        generated["targetObjFilename"] + ".co", "gfx950", sha256(args.object.read_bytes()).hexdigest(),
    )
    assert obj.sha256 == "bcec1ddaa0316b7519494eafc15b200e818f75c3bf12bf29474cec26434202a2"
    entry = add_entry(library, info, obj, [
        lambda p, d: p["operation"] == "Contraction_l_Alik_Bjlk_Cijk_Dijk",
        lambda p, d: p["a_type"] == "Half" and d["chip_id"] == 30112,
    ])

    shard = args.shard.read_bytes()
    shard_hash = sha256(shard).hexdigest()
    assert shard_hash == "0c3f33a9b11f8235efe44113be3390afd21cf9ac397fece798d43b0c58cc2325"
    snapshot = msgpack.unpackb(zlib.decompress(shard), raw=False, strict_map_key=False)
    legacy, = snapshot["solutions"]
    assert legacy["index"] == 0
    expected = legacy["customKernel"]
    mapping = legacy["sizeMapping"]
    assert entry.kernel.symbol == legacy["kernelName"] == expected["name"]
    assert (info.macro_tile, info.threads, info.grid) == (
        tuple(expected["macrotile"]), tuple(expected["threads"]), tuple(expected["grid"]),
    )
    assert len(info.arguments) == 33
    assert info.arguments == tuple(
        Argument(a["semantic"], a["type"], a.get("index", 0)) for a in expected["args"]
    )
    assert (info.workspace_type, *info.workspace_size_per_element) == (
        expected["workspaceType"], expected["workspaceSizePerElemC"], expected["workspaceSizePerElemBias"],
    )
    assert info.uniform_summation_order == expected["uniformSummationOrder"]
    assert (info.wavefront_size, info.cu_occupancy, info.math_clocks, info.prefetch_global_read) == (
        mapping["WavefrontSize"], mapping["CUOccupancy"], mapping["MathClocksUnrolledLoop"],
        mapping["PrefetchGlobalRead"],
    )
    assert info.lds_bytes == 12672
    assert entry.code_object.name == args.shard.name.removesuffix(".dat.zlib") + ".co"

    problem = {"operation": "Contraction_l_Alik_Bjlk_Cijk_Dijk", "a_type": "Half"}
    device = {"processor": "gfx950", "chip_id": 30112}
    assert select(library, problem, device) == entry
    assert select(library, dict(problem, a_type="Float"), device) is None
    assert select(library, problem, dict(device, processor="gfx942")) is None
    try:
        add_entry([], info, replace(obj, target="gfx942"), entry.predicates)
    except ValueError as exc:
        assert str(exc) == "Code object and launch targets differ"
    else:
        raise AssertionError("Mismatched code object target was accepted")

    assert "tensilelite.SolutionStructs" not in sys.modules
    assert "tensilelite.create_library.run" not in sys.modules
    output = {
        "symbol": info.symbol, "argument_count": len(info.arguments), "macro_tile": info.macro_tile,
        "threads": info.threads, "grid": info.grid, "wavefront_size": info.wavefront_size,
        "code_object": obj.name, "object_sha256": obj.sha256,
        "shard_sha256": shard_hash,
        "export_sha256": sha256(args.export.read_bytes()).hexdigest(),
        "selection": {"matched": 1, "rejected": 2},
    }
    args.receipt.parent.mkdir(parents=True, exist_ok=True)
    args.receipt.write_text(json.dumps(output, indent=2) + "\n")
    print(f"Matched the K0 record, gfx950 object name and all 33 arguments: {args.receipt}")


if __name__ == "__main__":
    main()
