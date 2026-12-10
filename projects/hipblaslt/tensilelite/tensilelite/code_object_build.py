# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Assemble one supported kernel and return its independent helper artifact."""

from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory

from .Toolchain.Component import Assembler, Linker


@dataclass(frozen=True)
class CodeObject:
    name: str
    data: bytes


@dataclass(frozen=True)
class BuildRequest:
    source: bytes
    target: str
    wavefront_size: int
    code_object_version: str
    custom_kernel_version: int | None
    conversion_helper: CodeObject | None


@dataclass(frozen=True)
class BuildResult:
    artifacts: tuple[CodeObject, ...] = ()
    diagnostics: tuple[str, ...] = ()


class CommandLineCodeObjectBuilder:
    """Keep the existing assembly and linker options behind a byte interface."""

    def __init__(self, clang: Path, *, build_id: str = "sha1"):
        self._clang = str(clang)
        self._build_id = build_id

    def build(self, request: BuildRequest) -> BuildResult:
        if (request.target, request.wavefront_size, request.code_object_version) != ("gfx950", 64, "4"):
            return BuildResult(diagnostics=("Unsupported target, wavefront or code object version",))
        if request.custom_kernel_version is not None:
            return BuildResult(diagnostics=("Custom kernels are outside the K0 build slice",))
        helper = request.conversion_helper
        if helper is None or not helper.data:
            return BuildResult(diagnostics=("Missing K0 conversion helper dependency",))
        if helper.name != "Kernels.so-000-gfx950.hsaco":
            return BuildResult(diagnostics=("Unexpected K0 conversion helper name",))

        stage = "prepare K0 build"
        try:
            with TemporaryDirectory(prefix="tensile-code-object-") as directory:
                work = Path(directory)
                source, relocatable, linked = work / "kernel.s", work / "kernel.o", work / "kernel.co"
                source.write_bytes(request.source)
                stage = "assemble K0"
                assembler = Assembler(self._clang, request.code_object_version)
                assembler(request.target, request.wavefront_size, str(source), str(relocatable))
                stage = "link K0"
                Linker(self._clang, self._build_id)([str(relocatable)], str(linked))
                stage = "read linked K0"
                built = CodeObject(linked.name, linked.read_bytes())
        except (OSError, RuntimeError) as error:
            return BuildResult(diagnostics=(f"{stage}: {error}",))
        return BuildResult(artifacts=(built, helper))
