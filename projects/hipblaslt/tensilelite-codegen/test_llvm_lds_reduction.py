# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import ctypes as ct
import struct


def check_lds_reduction(library, case_type, matrices_type, model_type):
    for profile, tile, threads, b_base, bank_bytes, capacity in (
            ("k0", 32, 256, 2176, 8192, 12672),
            ("16x16", 16, 64, 1152, 4096, 6400)):
        model = model_type(library, profile, tile)
        stage = getattr(library, f"lds_{profile}_stage")
        read = getattr(library, f"lds_{profile}_read")
        for phase in (stage, read):
            phase.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.c_uint64,
                              ct.c_void_p, ct.POINTER(ct.c_uint16)]
            phase.restype = ct.c_uint32

        for m, n, k in ((tile, tile, 32), (tile, tile, 77),
                        (tile - 3, tile - 5, 95)):
            case = case_type(m, n, k, 1, beta=2)
            matrices = matrices_type(case)
            packet = matrices.packed_args(1)
            sentinel = 0x7e42
            lds = (ct.c_uint16 * (capacity // 2))(*([sentinel] * (capacity // 2)))
            expected = list(lds)
            accumulators = [[0.0] * 4 for _ in range(threads)]
            for block, k_base in enumerate(range(0, k, 32)):
                for lane in range(threads):
                    assert stage(packet, 0, lane, block * 2, lds, None)
                bank = (block % 2) * bank_bytes
                for row in range(tile):
                    for inner in range(32):
                        byte = 2 * (row * 32 + inner)
                        value = matrices.a[matrices.sa * row + k_base + inner] if (
                            row < m and k_base + inner < k) else 0
                        expected[(bank + byte + byte // 128 * 8) // 2] = value
                for inner in range(32):
                    for column in range(tile):
                        byte = 2 * (inner * tile + column)
                        value = matrices.b[matrices.sb * (k_base + inner) + column] if (
                            column < n and k_base + inner < k) else 0
                        expected[(bank + b_base + byte + byte // 256 * 32) // 2] = value
                assert list(lds) == expected, (profile, case, block, "LDS byte placement or padding")

                for step in range(2):
                    fragments = []
                    for thread in range(threads):
                        slots = (ct.c_uint16 * 8)()
                        active = read(packet, 0, thread, block * 2 + step, lds, slots)
                        assert active == (k_base + 16 * step < k)
                        fragments.append(struct.unpack("<8e", bytes(slots)))
                    if k_base + 16 * step >= k:
                        continue
                    for thread in range(threads):
                        wave = thread // 64 * 64
                        lane = thread % 64
                        row = lane % 16
                        column = lane // 16 * 4
                        for output in range(4):
                            accumulators[thread][output] += sum(
                                fragments[wave + 16 * group + row][inner] *
                                fragments[wave + 16 * group + column + output][4 + inner]
                                for group in range(4) for inner in range(4))
            for thread, result in enumerate(accumulators):
                assert model.output(packet, 0, thread, (ct.c_float * 4)(*result))
            matrices.check_output()
    print("Six staged GEMM cases matched LDS bytes and independent scalar results")


def check_lds_ir(device_ir, *, wide_staging=None):
    import re

    blocks = dict(re.findall(r"^([a-zA-Z0-9_.]+):[^\n]*\n(.*?)(?=\n\n|\n})",
                             device_ir, re.M | re.S))
    fence = ('fence syncscope("workgroup") release\n'
             '  call void @llvm.amdgcn.s.barrier()\n'
             '  fence syncscope("workgroup") acquire')
    staging = {"": ("half",)}
    if wide_staging:
        staging[".wide"] = ("<4 x half>",) if wide_staging == "both" else ("half", "<4 x half>")
    wide_operands = {None: 0, "both": 2, "a": 1, "b": 1}[wide_staging]
    assert device_ir.count("load <4 x half>, ptr addrspace(1)") == 2 * wide_operands
    assert device_ir.count(fence) == 2 * len(staging), "each barrier must carry a workgroup memory fence"
    for suffix, load_types in staging.items():
        loop = blocks["lds.reduction" + suffix]
        assert fence in loop and f"label %lds.prefetch{suffix}, label %lds.compute{suffix}" in loop
        compute = blocks["lds.compute" + suffix]
        assert all(f"phi {load_type} " in compute for load_type in load_types)
        assert "load half, ptr addrspace(3)" in compute
        assert "llvm.amdgcn.mfma.f32.16x16x16f16" in compute
        assert f"label %lds.second.mfma{suffix}, label %lds.release{suffix}" in compute
        release = blocks["lds.release" + suffix]
        assert fence in release and f"label %lds.publish{suffix}, label %lds.done{suffix}" in release
        publish = blocks["lds.publish" + suffix]
        assert all(f"store {load_type} " in publish for load_type in load_types)
        assert f"br label %lds.reduction{suffix}" in publish
