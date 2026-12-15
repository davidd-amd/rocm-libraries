# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import ctypes as ct
import itertools
import struct


def check_split_case(reduction_step, operands, m, n, k, slices, *,
                     coalesced=False, round_robin=False, remap=False):
    tile = 32
    batches = 2
    split_count = len(slices)
    groups_x = (m + tile - 1) // tile
    groups_y = (n + tile - 1) // tile
    groups = groups_x * groups_y * split_count * batches
    stride_a, stride_b = k + 3, n + 5
    batch_a, batch_b = m * stride_a + 7, k * stride_b + 9
    a = (ct.c_uint16 * (batch_a * batches))()
    b = (ct.c_uint16 * (batch_b * batches))()

    def a_bits(batch, row, inner):
        return 1 + (batch * m + row) * k + inner

    def b_bits(batch, inner, column):
        return 0x4000 + (batch * k + inner) * n + column

    # Distinct FP16 bit patterns identify logical elements. Padding makes an
    # otherwise in-bounds read from outside a matrix visible to the check.
    for batch in range(batches):
        for i in range(batch_a):
            a[batch * batch_a + i] = 0x7BFF
        for i in range(batch_b):
            b[batch * batch_b + i] = 0x7BFE
        for row, inner in itertools.product(range(m), range(k)):
            a[batch * batch_a + row * stride_a + inner] = a_bits(batch, row, inner)
        for inner, column in itertools.product(range(k), range(n)):
            b[batch * batch_b + inner * stride_b + column] = b_bits(batch, inner, column)

    packed_gsu = split_count | (0x8000 if coalesced else 0) | (0x4000 if round_robin else 0)
    # WGM=2 transposes the 2-by-2 tile grid. Four XCC stripes redistribute
    # the workgroups first. Stagger factor 2 selects the start from mapped Y.
    packed_wgm = (4 << 16) | 2 if remap else 0
    packed_gsu |= 0x2002 << 16 if remap else 0
    args = ct.create_string_buffer(176)
    struct.pack_into("<8I", args, 0, 0, packed_gsu, packed_wgm, groups, m, n, batches, k)
    struct.pack_into("<QQ4Iff", args, 32, ct.addressof(a), ct.addressof(b),
                     stride_a, batch_a, stride_b, batch_b, 1.0, 0.0)

    if round_robin:
        coordinates = [(batch, x, y, split) for batch, split, y, x in itertools.product(
            range(batches), range(split_count), range(groups_y), range(groups_x))]
    else:
        coordinates = [(batch, x, y, split) for batch, y, split, x in itertools.product(
            range(batches), range(groups_y), range(split_count), range(groups_x))]
    if remap:
        assert groups_x == groups_y == 2
        stripes = [coordinates[start:start + groups // 4] for start in range(0, groups, groups // 4)]
        coordinates = list(itertools.chain.from_iterable(zip(*stripes)))

    position = (ct.c_uint32 * 4)()
    operand_position = (ct.c_uint32 * 5)()
    k_tile = ct.c_uint64()
    values = (ct.c_uint16 * 8)()
    threads = (0, 1, 15, 16, 32, 48, 64, 127, 128, 129, 191, 192, 255)
    for workgroup, (batch, tile_x, tile_y, split) in enumerate(coordinates):
        expected = slices[split]
        if remap:
            tile_x, tile_y = tile_y, tile_x
            # Rotate two 16-element MFMA steps as one DepthU=32 block.
            if tile_y == 1 and len(expected) >= 4:
                complete = tuple(start for start in expected if start < k - k % 32)
                expected = complete[2:] + complete[:2] + expected[len(complete):]
        mode = (m, n, k, coalesced, round_robin, remap, workgroup)
        for index, expected_k in enumerate(expected):
            assert reduction_step(args, workgroup, 0, index, position, ct.byref(k_tile)), (mode, index)
            assert tuple(position) == (batch, tile_x, tile_y, split), (mode, index, tuple(position))
            assert k_tile.value == expected_k, (mode, index, k_tile.value, expected_k)
            for thread in threads:
                lane, wave = thread % 64, thread // 64
                row = tile_x * tile + (wave % 2) * 16 + lane % 16
                column_base = tile_y * tile + (wave // 2) * 16
                column = column_base + lane % 16
                k_lane = 4 * (lane // 16)
                assert operands(args, workgroup, thread, k_tile.value, operand_position, values)
                assert tuple(operand_position) == (batch, row, column, column_base + k_lane, k_lane)
                indices = range(expected_k + k_lane, expected_k + k_lane + 4)
                expected_a = tuple(a_bits(batch, row, inner) if row < m and inner < k else 0
                                   for inner in indices)
                expected_b = tuple(b_bits(batch, inner, column) if column < n and inner < k else 0
                                   for inner in indices)
                assert tuple(values) == expected_a + expected_b, (mode, thread, index, tuple(values))
        assert not reduction_step(args, workgroup, 0, len(expected), position, ct.byref(k_tile)), mode
        assert tuple(position) == (batch, tile_x, tile_y, split), (mode, tuple(position))


def check_split_gemm(library, reduction_step, operands, *, pointer_array,
                     coalesced=False, lds=False):
    store = library.ordinary_k0_output
    store.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.POINTER(ct.c_float)]
    store.restype = ct.c_uint32
    m, n, k, batches = 3, 5, 73, 2
    partitions = ((tuple(range(32)), tuple(range(32, k))) if coalesced else
                  (tuple(range(32)) + tuple(range(64, k)), tuple(range(32, 64))))
    if lds:
        stage = library.lds_k0_stage
        read = library.lds_k0_read
        for phase in (stage, read):
            phase.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.c_uint64,
                              ct.c_void_p, ct.POINTER(ct.c_uint16)]
            phase.restype = ct.c_uint32
        storage = (ct.c_uint16 * (12672 // 2))()
    batch_c = m * n
    plane = batch_c * batches
    workspace = (ct.c_float * (plane * len(partitions)))(*([-12345] * (plane * len(partitions))))

    def a_value(batch, row, inner):
        return (7 * batch + 3 * row + inner) % 9 - 4

    def b_value(batch, inner, column):
        return (5 * batch + 4 * inner + 3 * column) % 11 - 5

    a = ct.create_string_buffer(struct.pack(f"<{m*k*batches}e", *(
        a_value(batch, row, inner) for batch, row, inner in itertools.product(
            range(batches), range(m), range(k)))))
    b = ct.create_string_buffer(struct.pack(f"<{k*n*batches}e", *(
        b_value(batch, inner, column) for batch, inner, column in itertools.product(
            range(batches), range(k), range(n)))))
    args = ct.create_string_buffer(176)
    groups = batches * len(partitions)
    header = 3 << 30 if pointer_array else 0
    gsu = len(partitions) | (0x8000 if coalesced else 0)
    struct.pack_into("<8I", args, 0, header, gsu, 0, groups, m, n, batches, k)
    struct.pack_into("<QQ4Iff", args, 32, ct.addressof(a), ct.addressof(b),
                     k, m * k, n, k * n, 7.0, 5.0)
    struct.pack_into("<QQ4I", args, 72, ct.addressof(workspace), ct.addressof(workspace),
                     m, batch_c, m, batch_c)
    if pointer_array:
        # Upper dwords must survive the address calculation. C and D still
        # refer to the raw workspace because conversion owns final output.
        offset_a, offset_b = (1 << 32) + 10, (2 << 32) + 18
        table_a = (ct.c_uint64 * batches)(*(ct.addressof(a) + batch * m * k * 2 - offset_a
                                              for batch in range(batches)))
        table_b = (ct.c_uint64 * batches)(*(ct.addressof(b) + batch * k * n * 2 - offset_b
                                              for batch in range(batches)))
        struct.pack_into("<QQ4I", args, 32, ct.addressof(table_a), ct.addressof(table_b), k, 0, n, 0)
        struct.pack_into("<QQ", args, 156, offset_a, offset_b)

    position, lane_position = (ct.c_uint32 * 4)(), (ct.c_uint32 * 5)()
    k_tile, fetched = ct.c_uint64(), (ct.c_uint16 * 8)()
    for workgroup in range(groups):
        # This shape fits in the first wave. Model its MFMA using the fragments
        # returned by the production operand builder for the actual split steps.
        accumulator = [[0.0] * 4 for _ in range(64)]
        for step in range((k + 15) // 16 + 1):
            if not reduction_step(args, workgroup, 0, step, position, ct.byref(k_tile)):
                break
            if lds and step % 2 == 0:
                for thread in range(256):
                    assert stage(args, workgroup, thread, step, storage, None)
            fragments = []
            for lane in range(64):
                if lds:
                    assert read(args, workgroup, lane, step, storage, fetched)
                else:
                    assert operands(args, workgroup, lane, k_tile.value, lane_position, fetched)
                fragments.append(struct.unpack("<8e", bytes(fetched)))
            for lane in range(64):
                row, column_start = lane % 16, (lane // 16) * 4
                for component in range(4):
                    column = column_start + component
                    accumulator[lane][component] += sum(
                        fragments[16 * group + row][inner] * fragments[16 * group + column][4 + inner]
                        for group, inner in itertools.product(range(4), repeat=2))
        else:
            raise AssertionError(f"split reduction did not end for workgroup {workgroup}")
        for lane, partial in enumerate(accumulator):
            assert store(args, workgroup, lane, (ct.c_float * 4)(*partial))

    for batch, column, row in itertools.product(range(batches), range(n), range(m)):
        offset = batch * batch_c + column * m + row
        partials = [workspace[split * plane + offset] for split in range(len(partitions))]
        expected = [sum(a_value(batch, row, inner) * b_value(batch, inner, column) for inner in part)
                    for part in partitions]
        assert partials == expected, (pointer_array, batch, row, column, partials, expected)
        assert sum(partials) == sum(a_value(batch, row, inner) * b_value(batch, inner, column)
                                    for inner in range(k))


def check_split(library, lds=False):
    reduction_step = library.ordinary_k0_reduction_step
    reduction_step.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.c_uint64,
                               ct.POINTER(ct.c_uint32), ct.POINTER(ct.c_uint64)]
    reduction_step.restype = ct.c_uint32
    operands = library.ordinary_k0_operands
    operands.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.c_uint64,
                         ct.POINTER(ct.c_uint32), ct.POINTER(ct.c_uint16)]
    operands.restype = ct.c_uint32

    # The audited 33x32 edge tile gives interleaved splits DepthU blocks
    # [0, 2, 4] and [1, 3]. Each block has two 16-element MFMA steps.
    check_split_case(reduction_step, operands, 33, 32, 160,
                     ((0, 16, 64, 80, 128, 144), (32, 48, 96, 112)))
    interleaved = ((0, 16, 128, 144), (32, 48, 160, 176), (64, 80, 192), (96, 112))
    coalesced = ((0, 16, 32, 48), (64, 80, 96, 112), (128, 144), (160, 176, 192))
    for round_robin in (False, True):
        # With six full blocks the short tail belongs to split 2 when
        # interleaved and split 3 when coalesced.
        check_split_case(reduction_step, operands, 33, 35, 201, interleaved,
                         round_robin=round_robin)
        check_split_case(reduction_step, operands, 33, 35, 201, coalesced,
                         round_robin=round_robin, coalesced=True)
    # Two full blocks across four splits leave the tail to the first empty split.
    check_split_case(reduction_step, operands, 33, 35, 73,
                     ((0, 16), (32, 48), (64,), ()), coalesced=True)
    check_split_case(reduction_step, operands, 33, 35, 201, interleaved,
                     round_robin=True, remap=True)
    for pointer_array in (False, True):
        check_split_gemm(library, reduction_step, operands, pointer_array=pointer_array)
        if lds:
            for coalesced in (False, True):
                check_split_gemm(library, reduction_step, operands, pointer_array=pointer_array,
                                 coalesced=coalesced, lds=True)
    if lds:
        print("Four staged split-K cases matched independent workspace sums")
