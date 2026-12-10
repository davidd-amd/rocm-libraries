# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Coordinate candidate timing and on-demand compilation through callbacks."""

from collections.abc import Callable, Iterable
from math import isfinite
from typing import TypeVar


Candidate = TypeVar("Candidate")
Settings = TypeVar("Settings")
BuildInput = TypeVar("BuildInput")
BuildOutput = TypeVar("BuildOutput")


def select_candidate(
    candidates: Iterable[Candidate],
    validate: Callable[[Candidate], Settings | None],
    benchmark: Callable[[Settings], float],
) -> tuple[Candidate, float] | None:
    best = None
    for candidate in candidates:
        settings = validate(candidate)
        if settings is None:
            continue
        elapsed = benchmark(settings)
        if isfinite(elapsed) and elapsed > 0 and (best is None or elapsed < best[1]):
            best = candidate, elapsed
    return best


def compile_on_demand(
    candidate: Candidate,
    validate: Callable[[Candidate], Settings | None],
    generate: Callable[[Settings], BuildInput],
    build: Callable[[BuildInput], BuildOutput],
) -> BuildOutput:
    settings = validate(candidate)
    if settings is None:
        raise ValueError("Candidate failed validation before generation")
    return build(generate(settings))
