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
