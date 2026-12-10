# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Private binding for the standalone TensileLite compute probes."""

from typing import NamedTuple

from . import _probe


class GenerationRequest(NamedTuple):
    probe: str
    target: str = "gfx950"
    wavefront_size: int = 64


class SourceUnit(NamedTuple):
    name: str
    language: str
    text: bytes
    dependencies: tuple[str, ...]


class ArgumentField(NamedTuple):
    name: str
    offset: int
    size: int
    value_type: str
    kind: str


class ArgumentLayout(NamedTuple):
    segment_bytes: int
    segment_alignment: int
    fields: tuple[ArgumentField, ...]


class Resources(NamedTuple):
    scalar_registers: int
    vector_registers: int
    accumulator_offset: int
    accumulator_registers: int
    group_segment_bytes: int
    private_segment_bytes: int
    max_workgroup_size: int


class GenerationResult(NamedTuple):
    request: GenerationRequest
    symbol: str
    entry_unit: str
    units: tuple[SourceUnit, ...]
    argument_layout: ArgumentLayout
    resources: Resources
    diagnostics: tuple[str, ...]


def generate(request: GenerationRequest) -> GenerationResult:
    """Generate one existing probe. Invalid settings produce no result."""
    if not isinstance(request, GenerationRequest):
        raise TypeError("request: expected GenerationRequest")
    if type(request.probe) is not str:
        raise TypeError("probe: expected str")
    if type(request.target) is not str:
        raise TypeError("target: expected str")
    if type(request.wavefront_size) is not int:
        raise TypeError("wavefront_size: expected int")
    text, symbol, layout, resources = _probe.generate_probe(*request)
    size, alignment, fields = layout
    entry = SourceUnit(f"{symbol}.s", "amdgpu-assembly", text, ())
    return GenerationResult(
        request,
        symbol,
        entry.name,
        (entry,),
        ArgumentLayout(
            size, alignment, tuple(ArgumentField(*field) for field in fields)
        ),
        Resources(*resources),
        (),
    )
