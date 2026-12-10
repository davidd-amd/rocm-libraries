# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Read and resolve the launch settings used by the scoped K0 input slice."""

from dataclasses import dataclass
from math import prod
from pathlib import Path


class ValidationError(ValueError):
    """An input setting is missing or outside the supported slice."""


@dataclass(frozen=True)
class LogicData:
    architecture: str
    explicit: dict[str, object]
    file_defaults: dict[str, object]


@dataclass(frozen=True)
class Capabilities:
    architecture: str
    wavefront_sizes: tuple[int, ...]


@dataclass(frozen=True)
class Settings:
    workgroup: tuple[int, int, int]
    wavefront_size: int
    global_split_u: int


def read_logic(path: str | Path) -> LogicData:
    """Read solution 0 and its declared defaults from a mapping format logic file."""
    import yaml

    with Path(path).open(encoding="utf-8") as stream:
        try:
            document = yaml.safe_load(stream)
        except yaml.YAMLError as error:
            raise ValidationError(f"{path}: invalid YAML") from error
    if not isinstance(document, dict) or not isinstance(
        document.get("ArchitectureName"), str
    ):
        raise ValidationError("Expected a logic mapping with ArchitectureName")
    solutions = document.get("Solutions")
    file_defaults = document.get("DefaultSolution", {})
    if not isinstance(solutions, list) or not isinstance(file_defaults, dict):
        raise ValidationError("Expected Solutions list and DefaultSolution mapping")
    selected = [
        row
        for row in solutions
        if isinstance(row, dict)
        and type(row.get("SolutionIndex")) is int
        and row["SolutionIndex"] == 0
    ]
    if len(selected) != 1:
        raise ValidationError("Expected exactly one solution with SolutionIndex 0")
    return LogicData(document["ArchitectureName"], selected[0], file_defaults)


def resolve_settings(
    data: LogicData, defaults: dict[str, object], capabilities: Capabilities
) -> Settings:
    """Resolve explicit, file, then global values for the K0 launch consumer."""
    if data.architecture != capabilities.architecture:
        raise ValidationError("ArchitectureName does not match target capabilities")
    values = defaults | data.file_defaults | data.explicit
    workgroup = values.get("WorkGroup")
    if (
        not isinstance(workgroup, (list, tuple))
        or len(workgroup) != 3
        or any(type(dim) is not int or dim < 1 for dim in workgroup)
    ):
        raise ValidationError("WorkGroup must contain three positive integers")
    wavefront = values.get("WavefrontSize")
    waves = capabilities.wavefront_sizes
    if type(wavefront) is int and wavefront == -1 and waves:
        # The product loader prefers wave32 when the target supports it.
        wavefront = min(waves)
    if (
        type(wavefront) is not int
        or wavefront not in (32, 64)
        or wavefront not in waves
    ):
        raise ValidationError("WavefrontSize is not supported on the selected target")
    if prod(workgroup) % wavefront:
        raise ValidationError("WorkGroup size must be a multiple of WavefrontSize")
    split = values.get("GlobalSplitU")
    if type(split) is not int or split < 1:
        raise ValidationError(
            "GlobalSplitU must be a positive integer for the K0 launch"
        )
    return Settings(tuple(workgroup), wavefront, split)


def launch_summary(settings: Settings) -> dict[str, int]:
    """Consume resolved settings without needing a YAML document or Solution."""
    threads = prod(settings.workgroup)
    return {
        "threads": threads,
        "waves": threads // settings.wavefront_size,
        "split": settings.global_split_u,
    }
