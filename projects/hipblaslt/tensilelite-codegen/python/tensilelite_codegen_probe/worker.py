# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Keep the incumbent library worker's result type at the adapter boundary."""

from . import GenerationRequest, generate


def generate_for_worker(
    request: GenerationRequest, worker_metadata, *, compress_source=None
):
    """Fill the source of a successful worker record with caller-supplied facts.

    File and object names, header and generation facts come from the caller.
    The standalone probe has no helper or production-only generation facts.
    """
    generated = generate(request)
    if (
        worker_metadata.err != 0
        or worker_metadata.isa != (9, 5, 0)
        or worker_metadata.wavefrontSize != generated.request.wavefront_size
    ):
        raise ValueError("worker_metadata: expected a successful gfx950 wave64 record")
    text = generated.units[0].text.decode("utf-8")
    return worker_metadata._replace(
        src=text if compress_source is None else compress_source(text)
    )


def _logical_k0_args(fields):
    """Map native ABI slots to the incumbent worker's logical argument order."""
    entries = [
        ("Gemm info", "GemmInfo"), ("kernel info0", "InternalArgs"),
        ("kernel info1", "InternalArgs1"), ("numWG", "NumWorkGroups"),
        *((f"SizesFree{i}", f"SizeFree{i}") for i in range(3)),
        ("SizesSum0", "SizeSum"),
        *((tensor, f"Address{tensor}") for tensor in "DCAB"),
        *((f"stride{tensor}{i}", f"Stride{tensor}{i}") for tensor in "DCAB" for i in range(2)),
        ("alpha", "Alpha"), ("beta", "Beta"), ("AddressScaleAlphaVec", "AddressScaleAlphaVec"),
        ("bias", "AddressBias"), ("biasType", "BiasType"), ("StrideBias", "StrideBias"),
        ("activationAlpha", "ActivationArg"), ("activationBeta", "ActivationArg"),
        ("activationType", "ActivationTypeArg"),
        *((f"batchOffset{tensor}", f"BatchOffset{tensor}") for tensor in "DCAB"),
    ]
    if set(fields) != {slot for slot, _ in entries}:
        raise ValueError("Product K0 native ABI differs from its worker argument map")
    args = [
        {"type": "uint32" if slot in ("alpha", "beta") else fields[slot], "semantic": semantic}
        for slot, semantic in entries
    ]
    args[next(i for i, (slot, _) in enumerate(entries) if slot == "activationBeta")]["index"] = 1
    return args


def _without_rocisa_comments(text):
    # The pinned writer's output option suppresses rendered instruction and
    # block comments. It keeps the literal descriptor and register comments.
    import re

    text = re.sub(r"/\*(?! Num (?:VGPR|AccVGPR|SGPR)).*?\*/", "", text, flags=re.S)
    lines = (
        s if s.startswith(("  .amdhsa_", "/* Num ")) else s.split("//", 1)[0].rstrip()
        for s in text.splitlines()
    )
    return "".join(s + "\n" for s in lines if s.strip())


def generate_product_for_worker(
    result_type, symbol, name, object_file, header, *, no_comments=False, compress_source=None
):
    from . import _probe

    (source, emitted_symbol, target, wave, lds, fields, occupancy, pgr, clocks,
     loops, bias_offset, scale_vgpr, tile, threads) = _probe.generate_product(symbol)
    if (emitted_symbol, target, wave) != (symbol, "gfx950", 64):
        raise ValueError("Product K0 native symbol or target differs from the admitted request")
    args = _logical_k0_args(fields)
    definition = {
        "name": symbol, "args": args, "macrotile": list(tile), "threads": [threads, 1, 1],
        "grid": ["TilesXYBatchGSU", "One", "One"], "workspaceType": "None",
        "workspaceSizePerElemC": 0, "workspaceSizePerElemBias": 0, "generated": True,
    }
    text = source.decode("utf-8")
    if no_comments:
        text = _without_rocisa_comments(text)
    if compress_source is not None:
        text = compress_source(text)
    return result_type(
        0, text, header, name, object_file, (9, 5, 0), wave, occupancy, pgr, clocks,
        definition, lds, loops, scale_vgpr, bias_offset,
    )
