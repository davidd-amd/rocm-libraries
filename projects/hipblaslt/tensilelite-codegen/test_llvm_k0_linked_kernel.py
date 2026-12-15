# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Replay the optimized IR from the standalone generator against the CPU GEMM oracle."""

import argparse
import ctypes as ct
import itertools
import os
from pathlib import Path
import re
import struct
import subprocess
from tempfile import TemporaryDirectory

from test_llvm_k0_routing import EXTERNAL_OFFSETS, PACKED_OFFSETS, POINTER_FIELDS
from test_llvm_ordinary_model import Case, Matrices

REPLACEMENTS = {
    "llvm.amdgcn.kernarg.segment.ptr": "cpu_kernarg",
    "llvm.amdgcn.workgroup.id.x": "cpu_workgroup_x",
    "llvm.amdgcn.workgroup.id.y": "cpu_workgroup_y",
    "llvm.amdgcn.workgroup.id.z": "cpu_workgroup_z",
    "llvm.amdgcn.workitem.id.x": "cpu_workitem_x",
    "llvm.amdgcn.s.barrier": "cpu_barrier",
    "llvm.amdgcn.mfma.f32.16x16x16f16": "cpu_mfma_vector",
}


def host_ir(device_ir):
    if "@tensilelite_tile_count" in device_ir:
        raise ValueError("The full LTO pipeline left an out-of-line device tile-count helper")
    # The GPU assigns the combined workgroup allocation an absolute LDS offset.
    pattern = (r"(?m)^(@llvm\.amdgcn\.kernel\.\w+\.lds = internal addrspace\(3\) global .+)"
               r", !absolute_symbol !\d+$")
    device_ir, changed = re.subn(pattern, r"\1", device_ir)
    if changed != 1:
        raise ValueError("Expected the full LTO pipeline's combined LDS allocation")
    device_ir = device_ir.replace("llvm.amdgcn.kernel.", "cpu_kernel_lds.")
    kernel_symbol = re.search(r"^define amdgpu_kernel void (@[a-zA-Z0-9_]+)\(", device_ir, re.M)[1]
    text = re.sub(r"^target triple =.*$", 'target triple = "x86_64-unknown-linux-gnu"',
                  device_ir, flags=re.M)
    text = re.sub(r"^target datalayout =.*\n", "", text, flags=re.M)
    text = text.replace("define amdgpu_kernel void", "define internal void").replace(" inreg ", " ")
    text = text.replace(' syncscope("workgroup")', "")
    for intrinsic, replacement in REPLACEMENTS.items():
        text = text.replace("@" + intrinsic + "(", "@" + replacement + "(")
        # Remove GPU intrinsic attributes from the CPU callbacks.
        text = re.sub(r"^(declare .*@" + replacement + r"\(.*\)) #\d+$", r"\1", text, flags=re.M)
    text = re.sub(r"^declare .*@cpu_mfma_vector\(.*\)\n", "", text, flags=re.M)
    if "@llvm.amdgcn." in text:
        raise ValueError("Unmapped device intrinsic")
    adapters = (
        "declare void @cpu_mfma(ptr, ptr, ptr)\n"
        "define internal <4 x float> @cpu_mfma_vector("
        "<4 x half> %b, <4 x half> %a, <4 x float> %acc, i32 %cbsz, i32 %abid, i32 %blgp) {\n"
        "  %b_ptr = alloca <4 x half>, align 8\n"
        "  %a_ptr = alloca <4 x half>, align 8\n"
        "  %acc_ptr = alloca <4 x float>, align 16\n"
        "  store <4 x half> %b, ptr %b_ptr, align 8\n"
        "  store <4 x half> %a, ptr %a_ptr, align 8\n"
        "  store <4 x float> %acc, ptr %acc_ptr, align 16\n"
        "  call void @cpu_mfma(ptr %b_ptr, ptr %a_ptr, ptr %acc_ptr)\n"
        "  %out = load <4 x float>, ptr %acc_ptr, align 16\n"
        "  ret <4 x float> %out\n"
        "}\n"
        "define void @cpu_kernel_lane(ptr %kernarg) {\n"
    )
    preload = "".join(f"  %word{i}_ptr = getelementptr i32, ptr %kernarg, i64 {i}\n"
                      f"  %word{i} = load i32, ptr %word{i}_ptr, align 4\n" for i in range(4))
    args = ", ".join(f"i32 %word{i}" for i in range(4)) + ", i32 0" * 8
    return (text + adapters + preload + f"  call void {kernel_symbol}({args}, "
            "[16 x i64] zeroinitializer)\n  ret void\n}\n")


def verify_matrix_cases(library, mode):
    launch = library.cpu_launch_group
    launch.argtypes = [ct.c_void_p, ct.c_uint32]
    launch.restype = None
    cases = [(Case(32, 32, k, 1), False)
             for k in (0, 1, 16, 17, 31, 32, 33, 63, 64, 65, 96, 97, 129, 256, 321)]
    cases += [
        (Case(29, 27, 95, 2, beta=2, scale=True, bias_type=4, activation=5), True),
        (Case(33, 37, 129, 1, beta=1), False),
        (Case(29, 27, 97, 1, alpha=-0.0, beta=1), True),
        (Case(1, 1, 3, 1), False),
    ]
    for case, pointer_array in cases:
        matrices = Matrices(case)
        groups = ((case.m + 31) // 32) * ((case.n + 31) // 32) * case.batches
        packet = matrices.packed_args(groups, pointer_array=pointer_array)
        for group in range(groups):
            launch(packet, group)
        matrices.check_output()
    print(f"PrefetchGlobalRead {mode}: {len(cases)} x86 workgroup replays match the scalar GEMM",
          flush=True)

    # The six full blocks plus tail exercise prefetched values across three
    # or four local blocks while each split writes its own workspace plane.
    case = Case(3, 5, 201, 2, alpha=7, beta=5)
    plane = case.m * case.n * case.batches
    full_blocks, _ = divmod(case.k, 32)
    for pointer_array, coalesced in itertools.product((False, True), repeat=2):
        matrices = Matrices(case)
        workspace = (ct.c_float * (2 * plane))(*([-12345] * (2 * plane)))
        groups = 2 * case.batches
        gsu = 2 | (0x8000 if coalesced else 0)
        args = matrices.packed_args(groups, gsu=gsu, pointer_array=pointer_array)
        struct.pack_into("<QQ4I", args, 72, ct.addressof(workspace), ct.addressof(workspace),
                         case.m, case.m * case.n, case.m, case.m * case.n)
        for group in range(groups):
            launch(args, group)
        blocks = ([range(full_blocks // 2), range(full_blocks // 2, full_blocks)] if coalesced
                  else [range(0, full_blocks, 2), range(1, full_blocks, 2)])
        tail_owner = 1 if coalesced else 0
        for split, batch, column, row in itertools.product(
                range(2), range(case.batches), range(case.n), range(case.m)):
            reduction = [k for block in blocks[split] for k in range(32 * block, 32 * block + 32)]
            if split == tail_owner:
                reduction.extend(range(full_blocks * 32, case.k))
            index = split * plane + (batch * case.n + column) * case.m + row
            expected = sum(matrices.a_value(batch, row, k) * matrices.b_value(batch, k, column)
                           for k in reduction)
            if workspace[index] != expected:
                raise ValueError(f"Wrong split-K workspace value at {split, batch, row, column}")
    print(f"PrefetchGlobalRead {mode}: four x86 split-K replays match the workspace oracle",
          flush=True)
    for external in (False, True):
        problems = [Matrices(Case(32, 32, 129, 1)),
                    Matrices(Case(17, 9, 65, 1, beta=1, scale=True))]
        pitch = 228 if external else 124
        prefix = 0 if external else 4 * len(problems)
        records = ct.create_string_buffer(prefix + pitch * len(problems))
        offsets = EXTERNAL_OFFSETS if external else PACKED_OFFSETS
        for i, problem in enumerate(problems):
            packet = problem.packed_args(1)
            for field, (input_byte, output_byte) in enumerate(zip(PACKED_OFFSETS, offsets, strict=True)):
                width = 8 if field in POINTER_FIELDS else 4
                start = prefix + i * pitch + output_byte
                records[start:start + width] = packet[16 + input_byte:16 + input_byte + width]
        launch_packet = ct.create_string_buffer(176)
        route = 2 if external else 1
        struct.pack_into("<4IQ", launch_packet, 0, (route << 30) | len(problems), 1, 0,
                         len(problems), ct.addressof(records))
        for group in range(len(problems)):
            launch(launch_packet, group)
        for problem in problems:
            problem.check_output()
    print(f"PrefetchGlobalRead {mode}: packed and external grouped records match scalar GEMM",
          flush=True)
    # Place A at an address with only the FP16 alignment guaranteed by the host.
    matrices = Matrices(Case(32, 32, 129, 1))
    packet = matrices.packed_args(1)
    shifted = ct.create_string_buffer(ct.sizeof(matrices.a) + 2)
    shifted_base = ct.addressof(shifted) + 2
    if shifted_base % 8 != 2:
        raise ValueError("The test requires a base with only two-byte alignment")
    ct.memmove(shifted_base, ct.addressof(matrices.a), ct.sizeof(matrices.a))
    struct.pack_into("<Q", packet, 32, shifted_base)
    launch(packet, 0)
    matrices.check_output()
    print("Two-byte-aligned global A also matches scalar GEMM.", flush=True)


def verify_long_reduction(library):
    launch = library.cpu_launch_group
    launch.argtypes = [ct.c_void_p, ct.c_uint32]
    launch.restype = None
    case = Case(64, 47, 1031, 2, beta=2, bias_type=4, scale=True, activation=5)
    matrices = Matrices(case)
    groups = 2 * 2 * case.batches
    # Stagger by the mapped X index, with 16 full blocks in the stagger window.
    packet = matrices.packed_args(groups, gsu=1 | (16 << 16), pointer_array=True)
    for group in range(groups):
        launch(packet, group)
    matrices.check_output()
    print("Staggered 64×47×1031, two pointer-array batches, matches scalar GEMM", flush=True)


def run_replay(args, work):
    ct.CDLL("libm.so.6", mode=ct.RTLD_GLOBAL)
    ct.CDLL("libgcc_s.so.1", mode=ct.RTLD_GLOBAL)

    for mode in range(3):
        device = subprocess.check_output([args.program, "--optimized-device-ir", str(mode)],
                                         text=True, env=dict(os.environ, PATH=""))
        ir = work / f"host-pgr{mode}.ll"
        obj = ir.with_suffix(".o")
        shared = ir.with_suffix(".so")
        ir.write_text(host_ir(device))
        subprocess.run([args.llc, "-O2", "-relocation-model=pic", "-verify-machineinstrs",
                        "-filetype=obj", ir, "-o", obj], check=True)
        subprocess.run([args.linker, "-shared", args.runtime, obj, "-o", shared], check=True)
        library = ct.CDLL(str(shared))
        verify_matrix_cases(library, mode)
        if mode == 2:
            verify_long_reduction(library)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "runtime", "llc", "linker"):
        parser.add_argument("--" + name, type=lambda path: Path(path).resolve(), required=True)
    with TemporaryDirectory(prefix="tensilelite-k0-linked-replay-") as work:
        run_replay(parser.parse_args(), Path(work))


if __name__ == "__main__":
    main()
