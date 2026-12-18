# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
import ctypes as ct
from pathlib import Path
import struct
import subprocess
import tempfile


# Byte offsets come from the captured gfx950 argument loads. The inline route uses
# the packed record fields after the 16-byte launch header.
PACKED_OFFSETS = (
    0, 4, 12, 8, 16, 32, 36, 24, 40, 44, 64, 80, 84, 56, 72, 76,
    48, 52, 88, 96, 104, 108, 120, 112, 116,
)
EXTERNAL_OFFSETS = (
    0, 4, 12, 8, 32, 64, 68, 40, 72, 76, 24, 56, 60, 16, 48, 52,
    80, 96, 144, 152, 160, 164, 192, 184, 188,
)
FIELD_VALUES = (
    65, 33, 47, 3, 0x327865403, 101, 201, 0x427865403, 102, 202,
    0x527865403, 103, 203, 0x627865403, 104, 204,
    0x3F800000, 0x40000000, 0x777777777, 0x999999999, 7, 19, 5, 0x3E99999A, 0x3FB00000,
)
POINTER_FIELDS = {4, 7, 10, 13, 18, 19}
BYTE_OFFSETS = (0x723000002, 0x723000003, 0x723000004, 0x723000005)


def write_fields(buffer, base, offsets):
    for index, (offset, bits) in enumerate(zip(offsets, FIELD_VALUES, strict=True)):
        struct.pack_into("<Q" if index in POINTER_FIELDS else "<I", buffer, base + offset, bits)


def check_routes(library):
    check = library.check_k0_route
    check.argtypes = [ct.c_void_p, ct.c_uint32, ct.POINTER(ct.c_uint64)]
    check.restype = ct.c_uint32
    field_count = 6 + len(FIELD_VALUES)
    output_type = ct.c_uint64 * field_count

    def verify(packet, workgroup, local, pointer_array=False, fields=FIELD_VALUES):
        output = output_type()
        assert check(packet, workgroup, output) == 1
        expected = ((local, int(pointer_array))
                    + (BYTE_OFFSETS if pointer_array else (0, 0, 0, 0))
                    + fields)
        assert tuple(output) == expected, (list(output), expected)

    def reject(packet, workgroup):
        output = output_type(*([123] * field_count))
        assert check(packet, workgroup, output) == 0
        assert tuple(output) == (123,) * field_count

    launch = ct.create_string_buffer(176)
    struct.pack_into("<II", launch, 0, 1, 1)
    write_fields(launch, 16, PACKED_OFFSETS)
    verify(launch, 11, 11)
    struct.pack_into("<I", launch, 0, (3 << 30) | 1)
    for offset, value in zip((156, 164, 148, 140), BYTE_OFFSETS, strict=True):
        struct.pack_into("<Q", launch, offset, value)
    verify(launch, 22, 22, pointer_array=True)

    # Skip two workgroups for the first record and zero for the second. A three-entry
    # prefix also forces the packed payload to begin at a four-byte-aligned address.
    grouped = ct.create_string_buffer(24)
    packed = ct.create_string_buffer(4 * 3 + 124 * 3)
    struct.pack_into("<II", grouped, 0, (1 << 30) | 3, 2)
    struct.pack_into("<Q", grouped, 16, ct.addressof(packed))
    struct.pack_into("<III", packed, 12, 1, 1, 1)
    write_fields(packed, 12 + 124 * 2, PACKED_OFFSETS)
    verify(grouped, 5, 3)
    reject(grouped, 38)
    # The audit's single packed zero-N problem contributes no output tiles.
    struct.pack_into("<II", grouped, 0, (1 << 30) | 1, 1)
    struct.pack_into("<III", packed, 4, 1, 0, 1)
    reject(grouped, 0)

    external = ct.create_string_buffer(228 * 2)
    struct.pack_into("<II", grouped, 0, (2 << 30) | 2, 2)
    struct.pack_into("<Q", grouped, 16, ct.addressof(external))
    struct.pack_into("<III", external, 0, 1, 1, 1)
    write_fields(external, 228, EXTERNAL_OFFSETS)
    verify(grouped, 7, 5)

    # Round UINT32_MAX to an exact 32-row tile count before selecting the next record.
    max_extent = (1 << 32) - 1
    last = (1 << 27) - 1
    write_fields(external, 0, EXTERNAL_OFFSETS)
    struct.pack_into("<III", external, 0, max_extent, 1, 1)
    struct.pack_into("<II", grouped, 0, (2 << 30) | 2, 1)
    verify(grouped, last, last, fields=(max_extent, 1, FIELD_VALUES[2], 1, *FIELD_VALUES[4:]))
    verify(grouped, last + 1, 0)

    # The external record also stops when the only problem has N=0.
    struct.pack_into("<I", external, 4, 0)
    struct.pack_into("<II", grouped, 0, (2 << 30) | 1, 1)
    reject(grouped, 0)
    struct.pack_into("<I", grouped, 0, (2 << 30))
    reject(grouped, 0)
    struct.pack_into("<II", grouped, 0, (2 << 30) | 2, 0)
    reject(grouped, 0)
    struct.pack_into("<I", grouped, 4, 1)
    struct.pack_into("<Q", grouped, 16, 0)
    reject(grouped, 0)


def main():
    parser = argparse.ArgumentParser()
    for option in ("program", "llc", "linker"):
        parser.add_argument("--" + option, required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="tl-llvm-k0-routing-") as directory:
        work = Path(directory)
        for mode, options in (("default", []), ("wide", ["--round-extents-in-64-bits"])):
            host_ir = work / f"routing-{mode}.ll"
            host_ir.write_bytes(subprocess.check_output([args.program, *options]))
            obj, shared = host_ir.with_suffix(".o"), host_ir.with_suffix(".so")
            subprocess.run([args.llc, "-O2", "-relocation-model=pic", "-filetype=obj",
                            host_ir, "-o", obj], check=True)
            subprocess.run([args.linker, "-shared", obj, "-o", shared], check=True)
            check_routes(ct.CDLL(str(shared)))
    print("Both rounding paths matched all four K0 routes, including the maximum unsigned extent.")


if __name__ == "__main__":
    main()
