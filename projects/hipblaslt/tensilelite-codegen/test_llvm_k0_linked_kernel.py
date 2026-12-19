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
    "llvm.amdgcn.sched.barrier": "cpu_sched_barrier",
    "llvm.amdgcn.mfma.f32.16x16x16f16": "cpu_mfma_vector",
    "llvm.amdgcn.mfma.f32.16x16x32.f16": "cpu_mfma_wide_k_vector",
    "llvm.amdgcn.mfma.f32.16x16x16bf16.1k": "cpu_mfma_bf16_vector",
    "llvm.amdgcn.mfma.f32.16x16x32.bf16": "cpu_mfma_wide_k_bf16_vector",
    "llvm.amdgcn.ds.read.tr16.b64.v4f16": "cpu_lds_transpose_vector",
    "llvm.amdgcn.global.load.lds": "cpu_lds_copy_vector",
}


def host_ir(device_ir, kernarg_bytes=176, *, expected_wide_loads=0, per_module=False):
    if "@tensilelite_tile_count" in device_ir:
        raise ValueError("Optimized IR has an out-of-line device tile-count helper")
    kernel_symbol = re.search(r"^define amdgpu_kernel void (@[a-zA-Z0-9_]+)\(", device_ir, re.M)[1]
    if per_module:
        pattern = (rf"^{re.escape(kernel_symbol)}\.lds = internal (?:unnamed_addr )?"
                   r"addrspace\(3\) global \[\d+ x i8\] (?:undef|poison), align 128$")
        if not re.search(pattern, device_ir, re.M):
            raise ValueError("Expected the per-module pipeline's direct LDS allocation")
    else:
        # The GPU assigns the combined workgroup allocation an absolute LDS offset.
        pattern = (r"(?m)^(@llvm\.amdgcn\.kernel\.\w+\.lds = internal addrspace\(3\) global .+)"
                   r", !absolute_symbol !\d+$")
        device_ir, changed = re.subn(pattern, r"\1", device_ir)
        if changed != 1:
            raise ValueError("Expected the full LTO pipeline's combined LDS allocation")
        device_ir = device_ir.replace("llvm.amdgcn.kernel.", "cpu_kernel_lds.")
    text = re.sub(r"^target triple =.*$", 'target triple = "x86_64-unknown-linux-gnu"',
                  device_ir, flags=re.M)
    text = re.sub(r"^target datalayout =.*\n", "", text, flags=re.M)
    text = text.replace("define amdgpu_kernel void", "define internal void").replace(" inreg ", " ")
    text = text.replace(' syncscope("workgroup")', "")
    for intrinsic, replacement in REPLACEMENTS.items():
        text = text.replace("@" + intrinsic + "(", "@" + replacement + "(")
        # Remove GPU intrinsic attributes from the CPU callbacks.
        text = re.sub(r"^(declare .*@" + replacement + r"\(.*\)) #\d+$", r"\1", text, flags=re.M)
    text = text.replace("@cpu_sched_barrier(i32 immarg)", "@cpu_sched_barrier(i32)")
    text = re.sub(r"^declare .*@cpu_mfma_(?:wide_k_)?(?:bf16_)?vector\(.*\)\n", "", text, flags=re.M)
    text = re.sub(r"^declare .*@cpu_lds_(transpose|copy)_vector\(.*\)\n", "", text, flags=re.M)
    if "@llvm.amdgcn." in text:
        raise ValueError("Unmapped device intrinsic")
    if expected_wide_loads:
        # Count executions of the eight-byte global operands in the CPU replay.
        text, count = re.subn(
            r"(?m)^(  %\S+ = load <4 x half>, ptr addrspace\(1\) .*?, align 8\b.*)$",
            r"\1\n  call void @cpu_record_wide_load()", text)
        if count != expected_wide_loads:
            raise ValueError(f"Expected {expected_wide_loads} wide global sites, found {count}")
        text += "\ndeclare void @cpu_record_wide_load()\n"
    adapters = "declare void @cpu_mfma(ptr, ptr, ptr, i32, i32)\n"
    for name, width, element in (("cpu_mfma_vector", 4, "half"),
                                  ("cpu_mfma_wide_k_vector", 8, "half"),
                                  ("cpu_mfma_bf16_vector", 4, "i16"),
                                  ("cpu_mfma_wide_k_bf16_vector", 8, "bfloat")):
        operand = f"<{width} x {element}>"
        bf16 = int(element != "half")
        adapters += (
            f"define internal <4 x float> @{name}("
            f"{operand} %b, {operand} %a, <4 x float> %acc, i32 %cbsz, i32 %abid, i32 %blgp) {{\n"
            f"  %b_ptr = alloca {operand}, align 16\n"
            f"  %a_ptr = alloca {operand}, align 16\n"
            f"  %acc_ptr = alloca <4 x float>, align 16\n"
            f"  store {operand} %b, ptr %b_ptr, align 16\n"
            f"  store {operand} %a, ptr %a_ptr, align 16\n"
            f"  store <4 x float> %acc, ptr %acc_ptr, align 16\n"
            f"  call void @cpu_mfma(ptr %b_ptr, ptr %a_ptr, ptr %acc_ptr, i32 {width}, i32 {bf16})\n"
            f"  %out = load <4 x float>, ptr %acc_ptr, align 16\n"
            f"  ret <4 x float> %out\n"
            f"}}\n"
        )
    if "@cpu_lds_transpose_vector(" in text:
        adapters += (
            "declare i64 @cpu_lds_transpose(ptr)\n"
            "define internal <4 x half> @cpu_lds_transpose_vector(ptr addrspace(3) %address) {\n"
            "  %source = addrspacecast ptr addrspace(3) %address to ptr\n"
            "  %bits = call i64 @cpu_lds_transpose(ptr %source)\n"
            "  %out = bitcast i64 %bits to <4 x half>\n"
            "  ret <4 x half> %out\n"
            "}\n"
        )
    if "@cpu_lds_copy_vector(" in text:
        adapters += (
            "declare void @cpu_lds_copy(ptr, ptr, i32, i32)\n"
            "define internal void @cpu_lds_copy_vector(ptr addrspace(1) %global, ptr addrspace(3) %lds, "
            "i32 %bytes, i32 %offset, i32 %flags) {\n"
            "  %source = addrspacecast ptr addrspace(1) %global to ptr\n"
            "  %destination = addrspacecast ptr addrspace(3) %lds to ptr\n"
            "  call void @cpu_lds_copy(ptr %source, ptr %destination, i32 %bytes, i32 %offset)\n"
            "  ret void\n}\n"
        )
    adapters += "define void @cpu_kernel_lane(ptr %kernarg) {\n"
    preload = "".join(f"  %word{i}_ptr = getelementptr i32, ptr %kernarg, i64 {i}\n"
                      f"  %word{i} = load i32, ptr %word{i}_ptr, align 4\n" for i in range(4))
    args = ", ".join(f"i32 %word{i}" for i in range(4)) + ", i32 0" * 8
    tail_words = (kernarg_bytes - 12 * 4) // 8
    return (text + adapters + preload + f"  call void {kernel_symbol}({args}, "
            f"[{tail_words} x i64] zeroinitializer)\n  ret void\n}}\n")


def launcher(library, threads):
    launch = library.cpu_launch_group
    launch.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32]
    launch.restype = None

    def launch_workgroup(packet, group):
        launch(packet, group, threads)

    return launch_workgroup


def grouped_packet(packets, groups, *, external_stride, gsu=1, kernarg_bytes=176):
    external = external_stride is not None
    stride = external_stride if external else 124
    prefix = 0 if external else 4 * len(packets)
    records = ct.create_string_buffer(prefix + stride * len(packets))
    offsets = EXTERNAL_OFFSETS if external else PACKED_OFFSETS
    for i, packet in enumerate(packets):
        for field, (input_byte, output_byte) in enumerate(zip(PACKED_OFFSETS, offsets, strict=True)):
            width = 8 if field in POINTER_FIELDS else 4
            start = prefix + i * stride + output_byte
            records[start:start + width] = packet[16 + input_byte:16 + input_byte + width]
    launch = ct.create_string_buffer(kernarg_bytes)
    route = 2 if external else 1
    struct.pack_into("<4IQ", launch, 0, (route << 30) | len(packets), gsu, 0,
                     groups, ct.addressof(records))
    launch.records = records
    return launch


def split_workspace_packet(matrices, gsu, *, pointer_array=False, tile_m=32, tile_n=32):
    case = matrices.case
    plane = case.m * case.n * case.batches
    workspace = (ct.c_float * (2 * plane))(*([-12345] * (2 * plane)))
    groups = 2 * case.batches * ((case.m + tile_m - 1) // tile_m) * ((case.n + tile_n - 1) // tile_n)
    packet = matrices.packed_args(groups, gsu=gsu, pointer_array=pointer_array)
    struct.pack_into("<QQ4I", packet, 72, ct.addressof(workspace), ct.addressof(workspace),
                     case.m, case.m * case.n, case.m, case.m * case.n)
    return workspace, packet


def check_split_workspace(matrices, workspace, coalesced, *, depth_u=32):
    case = matrices.case
    plane = case.m * case.n * case.batches
    full_blocks = case.k // depth_u
    if coalesced:
        first_slice_end = (full_blocks + 1) // 2
        blocks = [range(first_slice_end), range(first_slice_end, full_blocks)]
        tail_owner = min(1, full_blocks)
    else:
        blocks = [range(0, full_blocks, 2), range(1, full_blocks, 2)]
        tail_owner = full_blocks % 2
    for split, batch, column, row in itertools.product(
            range(2), range(case.batches), range(case.n), range(case.m)):
        reduction = [k for block in blocks[split]
                     for k in range(depth_u * block, depth_u * (block + 1))]
        if split == tail_owner:
            reduction.extend(range(full_blocks * depth_u, case.k))
        index = split * plane + (batch * case.n + column) * case.m + row
        expected = sum(matrices.a_value(batch, row, k) * matrices.b_value(batch, k, column)
                       for k in reduction)
        if workspace[index] != expected:
            raise ValueError(f"Wrong split-K workspace value at {split, batch, row, column}")


def verify_matrix_cases(library, mode):
    launch = launcher(library, 256)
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
    groups = 2 * case.batches
    for pointer_array, coalesced in itertools.product((False, True), repeat=2):
        matrices = Matrices(case)
        gsu = 2 | (0x8000 if coalesced else 0)
        workspace, packet = split_workspace_packet(matrices, gsu, pointer_array=pointer_array)
        for group in range(groups):
            launch(packet, group)
        check_split_workspace(matrices, workspace, coalesced)
    print(f"PrefetchGlobalRead {mode}: four x86 split-K replays match the workspace oracle",
          flush=True)
    for stride in (None, 228):
        problems = [Matrices(Case(32, 32, 129, 1)),
                    Matrices(Case(17, 9, 65, 1, beta=1, scale=True))]
        launch_packet = grouped_packet([p.packed_args(1) for p in problems], len(problems),
                                       external_stride=stride)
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
    launch = launcher(library, 256)
    case = Case(64, 47, 1031, 2, beta=2, bias_type=4, scale=True, activation=5)
    matrices = Matrices(case)
    groups = 2 * 2 * case.batches
    # Stagger by the mapped X index, with 16 full blocks in the stagger window.
    packet = matrices.packed_args(groups, gsu=1 | (16 << 16), pointer_array=True)
    for group in range(groups):
        launch(packet, group)
    matrices.check_output()
    print("Staggered 64×47×1031, two pointer-array batches, matches scalar GEMM", flush=True)


def verify_wide_staging(library, mode, operand, *, phase_boundaries=False, wide_k_tail=False):
    launch = launcher(library, 256)
    count = library.cpu_wide_load_count
    count.argtypes = []
    count.restype = ct.c_uint
    wide_operands = ("a", "b") if operand == "both" else (operand,)

    def replay(packet, group, wide_blocks):
        before = count()
        launch(packet, group)
        actual = count() - before
        expected = wide_blocks * len(wide_operands) * 256
        if actual != expected:
            raise ValueError(f"Expected {expected} wide loads in workgroup {group}, got {actual}")

    a_unaligned = (0,) if "a" in wide_operands else (5,)
    b_unaligned = (0,) if "b" in wide_operands else (5,)
    fixtures = (
            ("aligned pointer-array batches", Case(32, 32, 160, 2), (4, 4), True, None, (5, 5)),
            ("unaligned A in the second pointer-array batch", Case(32, 32, 160, 2), (4, 4), True, "a",
             (5, *a_unaligned)),
            ("unaligned B in the second pointer-array batch", Case(32, 32, 160, 2), (4, 4), True, "b",
             (5, *b_unaligned)),
            ("one complete tile and three M/N edges", Case(33, 33, 96, 1), (4, 4), False, None,
             (3, 0, 0, 0)),
            ("K tail", Case(32, 32, 161, 1), (4, 4), False, None, (5 if wide_k_tail else 0,)),
            ("odd A stride", Case(32, 32, 160, 1), (1, 4), False, None, a_unaligned),
            ("unaligned B stride", Case(32, 32, 160, 1), (4, 1), False, None, b_unaligned),
            ("two-byte-aligned A", Case(32, 32, 160, 1), (4, 4), False, "a", a_unaligned),
            ("two-byte-aligned B", Case(32, 32, 160, 1), (4, 4), False, "b", b_unaligned))
    if phase_boundaries:
        fixtures += tuple(
            (f"{blocks} aligned K blocks, pointer array {pointer_array}",
             Case(32, 32, 32 * blocks, 2, beta=2), (4, 4), pointer_array, None, (blocks, blocks))
            for blocks, pointer_array in itertools.product((1, 2, 3, 4, 6), (False, True)))
    if wide_k_tail:
        fixtures += tuple(
            (f"K={k}, pointer array {pointer_array}",
             Case(32, 32, k, 2, beta=2), (4, 4), pointer_array, None, (k // 32,) * 2)
            for k, pointer_array in itertools.product((1, 15, 16, 17, 31, 32, 33, 63, 64, 65, 97, 1025),
                                                      (False, True)))
    for label, case, alignments, pointer_array, misalign, wide_blocks in fixtures:
        matrices = Matrices(case, operand_alignments=alignments)
        packet = matrices.packed_args(len(wide_blocks), pointer_array=pointer_array)
        if misalign:
            operand = getattr(matrices, misalign)
            shifted = ct.create_string_buffer(ct.sizeof(operand) + 2)
            address = ct.addressof(shifted) + 2
            if address % 8 != 2:
                raise ValueError("The shifted operand must have only two-byte alignment")
            ct.memmove(address, ct.addressof(operand), ct.sizeof(operand))
            slot = 32 if misalign == "a" else 40
            if pointer_array:
                table_address, = struct.unpack_from("<Q", packet, slot)
                table = (ct.c_uint64 * case.batches).from_address(table_address)
                table[-1] += address - ct.addressof(operand)
            else:
                struct.pack_into("<Q", packet, slot, address)
        for group, blocks in enumerate(wide_blocks):
            replay(packet, group, blocks)
        matrices.check_output()
        print(f"PrefetchGlobalRead {mode}: {label} matches GEMM and expected load width", flush=True)

    split_depths = (160, 161) if wide_k_tail else (160,)
    for k, coalesced in itertools.product(split_depths, (False, True)):
        matrices = Matrices(Case(32, 32, k, 1), operand_alignments=(4, 4))
        gsu = 2 | (0x8000 if coalesced else 0)
        workspace, packet = split_workspace_packet(matrices, gsu)
        for group, blocks in enumerate((3, 2)):
            replay(packet, group, blocks)
        check_split_workspace(matrices, workspace, coalesced)
        print(f"PrefetchGlobalRead {mode}: split-K (K={k}, coalesced={coalesced}) matches the workspace oracle",
              flush=True)


def verify_distinct_pointer_batches(library):
    launch = launcher(library, 256)
    for case, stagger in ((Case(35, 19, 67, 2, beta=2), 0), (Case(64, 47, 1031, 2, beta=1), 16)):
        matrices = Matrices(case)
        groups_per_batch = ((case.m + 31) // 32) * ((case.n + 31) // 32)
        packet = matrices.packed_args(groups_per_batch * case.batches, gsu=1 | (stagger << 16),
                                      pointer_array=True)
        tables, buffers = {}, []
        for field, slot, offset, original, size in (
            ("a", 32, 4, matrices.a, matrices.ba), ("b", 40, 8, matrices.b, matrices.bb),
            ("c", 80, 16, matrices.c, matrices.bc), ("d", 72, 12, matrices.d, matrices.bd),
        ):
            batch_bytes = size * ct.sizeof(original._type_)
            allocations = [ct.create_string_buffer(offset + batch_bytes + 16) for _ in range(case.batches)]
            for batch, allocation in enumerate(allocations):
                ct.memset(ct.addressof(allocation), 0xA5, ct.sizeof(allocation))
                ct.memmove(ct.addressof(allocation) + offset, ct.addressof(original) + batch_bytes * batch,
                           batch_bytes)
            table = (ct.c_uint64 * case.batches)(*(ct.addressof(item) for item in allocations))
            if len(set(table)) != case.batches:
                raise ValueError("Pointer-array fixture requires distinct matrix bases")
            struct.pack_into("<Q", packet, slot, ct.addressof(table))
            tables[field] = table
            buffers.append((allocations, offset, batch_bytes))

        def gather_output():
            allocations, offset, batch_bytes = buffers[-1]
            for batch, allocation in enumerate(allocations):
                if allocation.raw[:offset] != b"\xa5" * offset or allocation.raw[-16:] != b"\xa5" * 16:
                    raise ValueError("K0 touched a pointer-array allocation guard")
                ct.memmove(ct.addressof(matrices.d) + batch_bytes * batch,
                           ct.addressof(allocation) + offset, batch_bytes)

        for group in range(groups_per_batch * case.batches):
            launch(packet, group)
        gather_output()
        matrices.check_output()
        if not stagger:
            expected = list(matrices.d)
            tables["a"][1] = tables["a"][0]
            for group in range(groups_per_batch, 2 * groups_per_batch):
                launch(packet, group)
            gather_output()
            if list(matrices.d[:matrices.bd]) != expected[:matrices.bd]:
                raise ValueError("Wrong second-batch A address contaminated the first output")
            if list(matrices.d[matrices.bd:]) == expected[matrices.bd:]:
                raise ValueError("The oracle did not detect the wrong second-batch A address")
        print(f"K0 distinct pointer arrays: {case.m}x{case.n}x{case.k}, stagger={stagger}, "
              "two batches match the scalar oracle and preserve guards.", flush=True)


def verify_split_workspace_fixture(library):
    launch = launcher(library, 256)
    for k, coalesced in itertools.product((17, 201), (False, True)):
        matrices = Matrices(Case(33, 5, k, 2, beta=2))
        workspace, packet = split_workspace_packet(matrices, 0x8002 if coalesced else 2)
        for group in range(8):
            launch(packet, group)
        check_split_workspace(matrices, workspace, coalesced)
        plane = 33 * 5 * 2
        for batch, column, row in itertools.product(range(2), range(5), range(33)):
            slot = (batch * 5 + column) * 33 + row
            output = batch * matrices.bd + column * matrices.sd + row
            matrices.d[output] = workspace[slot] + workspace[plane + slot] + 2 * matrices.c_value(batch, row, column)
        matrices.check_output()
    corrupted = (ct.c_float * (2 * plane + 1))(*([-12345] * (2 * plane + 1)))
    struct.pack_into("<QQ", packet, 72, ct.addressof(corrupted) + 4, ct.addressof(corrupted) + 4)
    for group in range(8):
        launch(packet, group)
    try:
        check_split_workspace(matrices, corrupted, True)
    except ValueError:
        pass
    else:
        raise ValueError("The workspace oracle missed a four-byte shifted base")
    print("K0 split workspace: four multi-tile replays pass, including empty split and CPU final output; "
          "wrong workspace offset fails.", flush=True)


def verify_direct_epilogue_fixture(library):
    launch = launcher(library, 256)
    for alpha, beta in ((1, 0), (0, 2), (1, 2)):
        matrices = Matrices(Case(33, 17, 65, 2, alpha=alpha, beta=beta))
        packet = matrices.packed_args(4)
        for group in range(4):
            launch(packet, group)
        matrices.check_output()
    print("K0 direct epilogue: null C at beta zero, null A/B at alpha zero, and active beta "
          "match the scalar oracle with padded outputs.", flush=True)


def verify_grouped_k1(library, *, bf16_bias=False):
    launch = launcher(library, 64)
    kernarg_bytes = 144
    for stride in (None, 196):
        # The empty record uses no workgroups. The other two start at distinct
        # offsets and exercise a long K loop, partial tiles and strided batches.
        problems = [Matrices(Case(1, 0, 0, 1)),
                    Matrices(Case(16, 16, 129, 1)),
                    Matrices(Case(19, 9, 65, 2, beta=2, scale=True, bias_type=4, activation=5))]
        if bf16_bias:
            problems.append(Matrices(Case(21, 11, 33, 2, beta=2, scale=True, bias_type=7)))
        groups = sum(((p.case.m + 15) // 16) * ((p.case.n + 15) // 16) * p.case.batches
                     for p in problems)
        launch_packet = grouped_packet([p.packed_args(1) for p in problems], groups,
                                       external_stride=stride, kernarg_bytes=kernarg_bytes)
        for group in range(groups + 1):
            launch(launch_packet, group)
        for problem in problems:
            problem.check_output()
        label = f"external {stride}-byte" if stride else "packed 124-byte"
        print(f"K1 {label} records: {groups} workgroups match scalar GEMM.", flush=True)

        skewed = [Matrices(case) for case in (
            Case(7, 9, 33, 1), Case(79, 65, 97, 1), Case(9, 17, 16, 2),
            Case(18, 20, 61, 1, beta=2), Case(65, 96, 97, 2), Case(3, 5, 15, 1, beta=1),
            Case(31, 16, 64, 3), Case(16, 33, 87, 1), Case(47, 19, 33, 2, beta=2),
        )]
        launch_packet = grouped_packet([problem.packed_args(1) for problem in skewed], 116,
                                       external_stride=stride, kernarg_bytes=kernarg_bytes)
        for group in range(117):
            launch(launch_packet, group)
        for problem in skewed:
            problem.check_output()
        print(f"K1 {label} skewed fixture: 116 workgroups match scalar GEMM.", flush=True)

        for coalesced in (False, True):
            matrices = Matrices(Case(3, 5, 201, 2, alpha=7, beta=5))
            gsu = 2 | (0x8000 if coalesced else 0)
            workspace, packet = split_workspace_packet(matrices, gsu)
            groups = 2 * matrices.case.batches
            launch_packet = grouped_packet([packet], groups, external_stride=stride,
                                           gsu=gsu, kernarg_bytes=kernarg_bytes)
            for group in range(groups):
                launch(launch_packet, group)
            check_split_workspace(matrices, workspace, coalesced)
        print(f"K1 {label} records: both split-K schedules match the workspace oracle.", flush=True)

    matrices = Matrices(Case(13, 19, 97, 1, alpha=-0.0, beta=1))
    packet = ct.create_string_buffer(matrices.packed_args(2).raw[:kernarg_bytes], kernarg_bytes)
    # Route 3 is reserved for the longer pointer-array launch used by K0.
    struct.pack_into("<I", packet, 0, 3 << 30)
    before = bytes(matrices.d)
    launch(packet, 0)
    if bytes(matrices.d) != before:
        raise ValueError("K1 read a pointer-array launch without its offset fields")
    struct.pack_into("<I", packet, 0, 0)
    for group in range(2):
        launch(packet, group)
    matrices.check_output()
    print("K1 inline launch: alpha-zero output matches the oracle and route 3 leaves it untouched.",
          flush=True)


def verify_k0_bf16_bias(library):
    launch = launcher(library, 256)
    cases = (Case(21, 11, 33, 2, beta=2, scale=True, bias_type=7),
             Case(17, 13, 0, 2, beta=2, bias_type=7),
             Case(33, 11, 65, 2, beta=2, bias_type=0),
             Case(19, 9, 65, 1, beta=2, scale=True, bias_type=4, activation=5),
             Case(5, 11, 17, 1))
    for case, pointer_array in itertools.product(cases, (False, True)):
        matrices = Matrices(case)
        groups = ((case.m + 31) // 32) * ((case.n + 31) // 32) * case.batches
        packet = matrices.packed_args(groups, pointer_array=pointer_array)
        for group in range(groups):
            launch(packet, group)
        matrices.check_output()
    print("K0 BF16 bias: strided and pointer-array batches match the scalar GEMM.", flush=True)


class RoundingMatrices(Matrices):
    def __init__(self, cd_format):
        self.mantissa_scale = 128 if cd_format == "bf16" else 1024
        self.max_finite = float.fromhex("0x1.fep127") if cd_format == "bf16" else 65504
        super().__init__(Case(3, 9, 0, 2, beta=1, bias_type=0), cd_format=cd_format)

    def c_value(self, batch, row, column):
        if row == 2:
            return -self.max_finite if (column + batch) % 2 else self.max_finite
        return 1.0 + ((batch + row + column) % 2) / self.mantissa_scale

    def bias_value(self, batch, row):
        return 0.0 if row == 2 else 0.5 / self.mantissa_scale


def verify_precision(library, *, grouped, cd_format, bf16_bias, bf16_ab, matrix_k=16, depth_u=32,
                     b_k_contiguous=False):
    tile_m = 16 if grouped else 32
    tile_n = 64 if matrix_k == 32 else tile_m
    kernarg_bytes = 144 if grouped else 176
    launch = launcher(library, 64 if grouped else 256)
    cases = (Case(tile_m + 2, tile_n + 3, 65, 2, alpha=0.375, beta=1.25, scale=True,
                  bias_type=7 if bf16_bias else 4),
             Case(5, 3, 17, 2, beta=0),
             Case(3, 7, 95, 2, alpha=0, beta=2))
    if matrix_k == 32:
        cases += tuple(Case(7, 11, k, 1, beta=2)
                       for k in (0, 31, 32, 33, 63, 64, 127, 128, 129, 257))
    problems = [Matrices(case, cd_format=cd_format, ab_is_bf16=bf16_ab, b_k_contiguous=b_k_contiguous)
                for case in cases]
    narrow_output = cd_format != "f32"
    if narrow_output:
        problems.append(RoundingMatrices(cd_format))

    def group_count(problem):
        case = problem.case
        return ((case.m + tile_m - 1) // tile_m) * ((case.n + tile_n - 1) // tile_n) * case.batches

    def verify_route(selected, packet_for, label):
        groups = sum(map(group_count, selected))
        for problem in selected:
            problem.d[:] = [problem.encode_cd(12345)] * len(problem.d)
        before = [bytes(problem.d) for problem in selected]
        for invalid in ((0, 2, 0x8002) if narrow_output else ()):
            packet = packet_for(groups, invalid)
            for group in range(groups + 1):
                launch(packet, group)
            if [bytes(problem.d) for problem in selected] != before:
                raise AssertionError(f"{cd_format} C/D {label} accepted GSU {invalid}")
        packet = packet_for(groups, 1)
        for group in range(groups + 1):
            launch(packet, group)
        for problem in selected:
            problem.check_output()

    for problem in problems:
        def inline_packet(groups, split):
            packet = problem.packed_args(groups, gsu=split)
            return ct.create_string_buffer(packet.raw[:kernarg_bytes], kernarg_bytes) if grouped else packet

        verify_route([problem], inline_packet, "inline")
        if not grouped:
            verify_route([problem],
                         lambda groups, split: problem.packed_args(groups, gsu=split, pointer_array=True),
                         "pointer-array")

    if grouped:
        packets = [problem.packed_args(1) for problem in problems]
        for stride in (None, 196):
            def grouped_launch(groups, split):
                return grouped_packet(packets, groups, external_stride=stride, gsu=split,
                                      kernarg_bytes=kernarg_bytes)

            verify_route(problems, grouped_launch, "packed" if stride is None else "external")

    if narrow_output:
        rounding = problems[-1]
        expected_ties = (0x3f80, 0x3f82, 0x7f7f) if cd_format == "bf16" else (0x3c00, 0x3c02, 0x7bff)
        if tuple(rounding.d[:3]) != expected_ties:
            raise AssertionError(f"{cd_format} C/D failed ties-to-even or max finite: {tuple(rounding.d[:3])}")
        print(f"{cd_format} C/D: scalar results, exact ties, untouched padding, and split rejection", flush=True)
    if bf16_ab and not narrow_output:
        for coalesced in (False, True):
            problem = Matrices(Case(3, 5, 201, 2, alpha=7, beta=5), ab_is_bf16=True,
                               b_k_contiguous=b_k_contiguous)
            gsu = 0x8002 if coalesced else 2
            workspace, packet = split_workspace_packet(problem, gsu, tile_m=tile_m, tile_n=tile_n)
            groups = 2 * group_count(problem)
            if grouped:
                packet = grouped_packet([packet], groups, external_stride=196,
                                        gsu=gsu, kernarg_bytes=kernarg_bytes)
            for group in range(groups):
                launch(packet, group)
            check_split_workspace(problem, workspace, coalesced, depth_u=depth_u)
    if bf16_ab:
        print("BF16 A/B: fractional input scalar results match", flush=True)


def compile_replay(args, work, selection, kernarg_bytes, *, expected_wide_loads=0):
    command = [args.program, "--optimized-device-ir", selection]
    if args.target != "gfx950":
        command.append(args.target)
    device = subprocess.check_output(command, text=True, env=dict(os.environ, PATH=""))
    ir = work / f"host-{selection}.ll"
    obj = ir.with_suffix(".o")
    shared = ir.with_suffix(".so")
    ir.write_text(host_ir(device, kernarg_bytes, expected_wide_loads=expected_wide_loads,
                          per_module=args.per_module))
    subprocess.run([args.llc, "-O2", "-relocation-model=pic", "-verify-machineinstrs",
                    "-filetype=obj", ir, "-o", obj], check=True)
    subprocess.run([args.linker, "-shared", args.runtime, obj, "-o", shared], check=True)
    return ct.CDLL(str(shared))


def verify_depth64(library, *, tile_n):
    launch = launcher(library, 256)
    for k in (*range(128), 128, 129, 191, 192, 193, 257):
        problem = Matrices(Case(7, 11, k, 1, alpha=0.5, beta=2))
        packet = problem.packed_args(1)
        launch(packet, 0)
        problem.check_output()

    for pointer_array in (False, True):
        problem = Matrices(Case(33, tile_n + 15, 225, 2, beta=1, scale=True, bias_type=4))
        packet = problem.packed_args(8, pointer_array=pointer_array)
        for group in range(8):
            launch(packet, group)
        problem.check_output()

    for k, coalesced in itertools.product((31, 65, 128, 193, 321), (False, True)):
        problem = Matrices(Case(3, 5, k, 2, alpha=7, beta=5))
        gsu = 0x8002 if coalesced else 2
        workspace, packet = split_workspace_packet(problem, gsu, tile_n=tile_n)
        for group in range(4):
            launch(packet, group)
        check_split_workspace(problem, workspace, coalesced, depth_u=64)
    print("DepthU 64: all K tails, multi-block and pointer-array GEMMs, and both split workspaces match",
          flush=True)


def run_replay(args, work):
    ct.CDLL("libm.so.6", mode=ct.RTLD_GLOBAL)
    ct.CDLL("libgcc_s.so.1", mode=ct.RTLD_GLOBAL)
    if args.depth64 and not args.bf16_ab:
        prefetch = args.prefetch if args.prefetch is not None else 1
        suffix = "-depth64-mfma32-profile" if args.matrix_k == 32 else "-depth64"
        tile_n = 64 if args.matrix_k == 32 else 32
        verify_depth64(compile_replay(args, work, f"{prefetch}{suffix}", 176), tile_n=tile_n)
        return
    if args.k0_geometry:
        selection = args.k0_geometry
        tile_m, tile_n = map(int, selection.split("-", 1)[0].split("x"))
        threads = 512 if selection == "32x64" else 256
        library = compile_replay(args, work, selection, 176)
        launch = launcher(library, threads)
        cases = (Case(tile_m, tile_n, 160, 1), Case(tile_m, tile_n, 225, 2, beta=1),
                 Case(tile_m + 1, tile_n + 1, 97, 2, beta=1),
                 Case(1, 1, 3, 1), Case(31, 47, 95, 2, alpha=3, beta=2),
                 Case(32, 64, 0, 1, beta=1),
                 Case(29, 53, 95, 2, beta=2, scale=True, bias_type=4, activation=5))
        direct_copy = any(tag in selection for tag in ("-direct128-", "-interleaved128-"))
        alignments = (8, 8) if direct_copy else (4, 4)
        copies = library.cpu_wide_load_count
        copies.restype = ct.c_uint
        for case in cases:
            matrices = Matrices(case, operand_alignments=alignments)
            groups = ((case.m + tile_m - 1) // tile_m) * ((case.n + tile_n - 1) // tile_n) * case.batches
            packet = matrices.packed_args(groups)
            copies_before = copies()
            for group in range(groups):
                launch(packet, group)
            matrices.check_output()
            checks_copies = case is cases[0] or (case is cases[1] and "-separate-" in selection)
            expected_copies = groups * 2 * threads * (case.k // 32)
            if direct_copy and checks_copies and copies() - copies_before != expected_copies:
                raise ValueError(f"K={case.k} must copy both operands for every full K block")
        reduction_lengths = (17, 201, 224) if direct_copy else (17, 201)
        for k, coalesced in itertools.product(reduction_lengths, (False, True)):
            matrices = Matrices(Case(tile_m + 1, tile_n + 1, k, 2), operand_alignments=alignments)
            workspace, packet = split_workspace_packet(matrices, 0x8002 if coalesced else 2,
                                                        tile_m=tile_m, tile_n=tile_n)
            for group in range(16):
                launch(packet, group)
            check_split_workspace(matrices, workspace, coalesced)
        print(f"{selection}: full tile, edges, batches, K tails, direct epilogue, and both split-K schedules "
              "match CPU GEMM", flush=True)
        return
    if args.cd_format != "f32" or args.bf16_ab:
        selection = "k1" if args.k1 else str(args.prefetch) if args.prefetch is not None else "k0"
        for flag, suffix in ((args.cd_format != "f32", f"-{args.cd_format}-cd"),
                             (args.bf16_bias, "-bf16-bias"), (args.bf16_ab, "-bf16-ab"),
                             (args.depth64, "-depth64"), (args.matrix_k == 32, "-mfma32-profile"),
                             (args.b_k, "-b-k")):
            if flag:
                selection += suffix
        library = compile_replay(args, work, selection, 144 if args.k1 else 176)
        verify_precision(library, grouped=args.k1, cd_format=args.cd_format, bf16_bias=args.bf16_bias,
                         bf16_ab=args.bf16_ab, matrix_k=args.matrix_k, depth_u=64 if args.depth64 else 32,
                         b_k_contiguous=args.b_k)
        return
    if args.k1:
        selection = "k1-bf16-bias" if args.bf16_bias else "k1"
        verify_grouped_k1(compile_replay(args, work, selection, 144), bf16_bias=args.bf16_bias)
        return
    if args.bf16_bias:
        verify_k0_bf16_bias(compile_replay(args, work, "k0-bf16-bias", 176))
        return

    for mode in range(3):
        wide_operands = 2 if args.k0_wide_operand == "both" else 1
        wide_sites = (3 if mode == 2 else 2) * wide_operands if args.k0_wide_staging else 0
        if mode == 2 and args.early_lds_publish:
            wide_sites += 2  # Single-tile and primed entry paths each issue the first tile.
        if mode == 2 and args.alternate_load_registers:
            wide_sites += 2  # Each loop phase has its own pair of issuing loads.
        library = compile_replay(args, work, str(mode), 176, expected_wide_loads=wide_sites)
        verify_matrix_cases(library, mode)
        if args.k0_wide_staging:
            verify_wide_staging(library, mode, args.k0_wide_operand,
                                phase_boundaries=mode == 2 and args.alternate_load_registers,
                                wide_k_tail=mode == 1 and args.wide_k_tail)
        if mode == 2:
            verify_distinct_pointer_batches(library)
            verify_split_workspace_fixture(library)
            verify_direct_epilogue_fixture(library)
            verify_long_reduction(library)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "runtime", "llc", "linker"):
        parser.add_argument("--" + name, type=lambda path: Path(path).resolve(), required=True)
    parser.add_argument("--k1", action="store_true")
    parser.add_argument("--bf16-bias", action="store_true")
    cd = parser.add_mutually_exclusive_group()
    cd.add_argument("--f16-cd", dest="cd_format", action="store_const", const="f16")
    cd.add_argument("--bf16-cd", dest="cd_format", action="store_const", const="bf16")
    parser.set_defaults(cd_format="f32")
    parser.add_argument("--prefetch", type=int, choices=(0, 1, 2))
    parser.add_argument("--depth64", action="store_true")
    parser.add_argument("--matrix-k", type=int, choices=(16, 32), default=16)
    parser.add_argument("--b-k", action="store_true")
    parser.add_argument("--bf16-ab", action="store_true")
    geometry = parser.add_mutually_exclusive_group()
    for shape in ("32x64", "32x64-256", "32x64-256-mfma32",
                  "32x64-256-mfma32-guarded", "32x64-256-mfma32-separate",
                  "32x64-256-mfma32-transpose", "64x32-256-mfma32", "64x64-256-mfma32",
                  "64x64-256-mfma32-transpose", "64x64-256-mfma32-direct128-p0",
                  "64x64-256-mfma32-direct128-p2", "64x64-256-mfma32-interleaved128-p1",
                  "64x64-256-mfma32-interleaved128-p2", "64x64-256-mfma32-direct128-separate-p1"):
        geometry.add_argument(f"--k0-{shape}", dest="k0_geometry", action="store_const", const=shape)
    parser.add_argument("--target", choices=("gfx950", "gfx90a", "gfx942"), default="gfx950")
    parser.add_argument("--per-module", action="store_true")
    parser.add_argument("--k0-wide-staging", action="store_true")
    parser.add_argument("--early-lds-publish", action="store_true")
    parser.add_argument("--alternate-load-registers", action="store_true")
    parser.add_argument("--wide-k-tail", action="store_true")
    parser.add_argument("--k0-wide-operand", choices=("both", "a", "b"), default="both")
    args = parser.parse_args()
    special_k = args.depth64 or args.matrix_k == 32
    if args.b_k and not (args.bf16_ab and args.matrix_k == 32):
        parser.error("--b-k requires the BF16 MFMA32 replay")
    if args.matrix_k == 32 and not (args.depth64 or args.bf16_ab):
        parser.error("--matrix-k requires --depth64 or --bf16-ab")
    if special_k and (args.k1 or args.k0_geometry or args.target != "gfx950"):
        parser.error("DepthU 64 and MFMA32 precision replay cover gfx950 K0")
    if args.depth64 and not args.bf16_ab and (args.cd_format != "f32" or args.bf16_bias):
        parser.error("--depth64 alternate output format replay requires --bf16-ab")
    if args.prefetch is not None and (args.k1 or args.k0_geometry or
                                     (args.cd_format == "f32" and not args.bf16_ab and not args.depth64)):
        parser.error("--prefetch requires the precision or DepthU 64 replay for ordinary 32x32 K0")
    with TemporaryDirectory(prefix="tensilelite-linked-replay-") as work:
        run_replay(args, Path(work))


if __name__ == "__main__":
    main()
