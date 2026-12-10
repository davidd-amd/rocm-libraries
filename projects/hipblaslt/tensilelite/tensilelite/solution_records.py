# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Construct and select immutable kernel records without writer state."""

from collections.abc import Callable, Mapping, Sequence
from dataclasses import dataclass
from math import prod


@dataclass(frozen=True)
class Argument:
    semantic: str
    dtype: str
    index: int = 0


@dataclass(frozen=True)
class KernelInfo:
    symbol: str
    target: str
    wavefront_size: int
    macro_tile: tuple[int, int, int]
    threads: tuple[int, int, int]
    grid: tuple[str, str, str]
    arguments: tuple[Argument, ...]
    lds_bytes: int
    workspace_type: str
    workspace_size_per_element: tuple[int, int]
    uniform_summation_order: bool
    cu_occupancy: int
    math_clocks: int
    prefetch_global_read: int


@dataclass(frozen=True)
class CodeObjectReference:
    name: str
    target: str
    sha256: str


Properties = Mapping[str, object]
Predicate = Callable[[Properties, Properties], bool]


@dataclass(frozen=True)
class LibraryEntry:
    kernel: KernelInfo
    code_object: CodeObjectReference
    predicates: tuple[Predicate, ...]


def add_entry(
    library: list[LibraryEntry],
    kernel_info: KernelInfo,
    code_object: CodeObjectReference,
    predicates: Sequence[Predicate],
) -> LibraryEntry:
    if code_object.target != kernel_info.target:
        raise ValueError("Code object and launch targets differ")
    identity = (kernel_info.target, kernel_info.symbol)
    if any((entry.kernel.target, entry.kernel.symbol) == identity for entry in library):
        raise ValueError("Duplicate kernel symbol for this target")
    if (not kernel_info.arguments or kernel_info.wavefront_size not in (32, 64)
            or any(n <= 0 for n in kernel_info.threads)
            or prod(kernel_info.threads) % kernel_info.wavefront_size):
        raise ValueError("Invalid launch metadata")
    if not predicates:
        raise ValueError("A library entry needs explicit predicates")
    row = LibraryEntry(kernel_info, code_object, tuple(predicates))
    library.append(row)
    return row


def select(
    library: Sequence[LibraryEntry], problem: Properties, device: Properties,
) -> LibraryEntry | None:
    for entry in library:
        if entry.kernel.target == device.get("processor") and all(
            predicate(problem, device) for predicate in entry.predicates
        ):
            return entry
    return None
