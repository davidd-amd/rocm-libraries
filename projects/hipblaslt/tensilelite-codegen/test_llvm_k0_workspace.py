# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import ctypes as ct
import struct


def check_workspace(library):
    store = library.ordinary_k0_output
    store.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.POINTER(ct.c_float)]
    store.restype = ct.c_uint32

    m, n, batches, splits = 33, 35, 2, 3
    # Distinct pitches isolate the source of the split plane and the destination element.
    stride_c, batch_c = 42, 1489
    stride_d, batch_d = 37, 1306
    plane = m + (n - 1) * stride_c + (batches - 1) * batch_c
    sentinel = -321.0
    vector = ct.c_float * 4
    buffer_size = plane * splits + 64 * stride_c
    direct_input = (ct.c_float * buffer_size)(*([123.0] * buffer_size))
    scale = (ct.c_float * 64)(*([2.0] * 64))
    bias = (ct.c_float * 64)(*([3.0] * 64))

    def partial(split, batch, row, column):
        return 100_000 * split + 10_000 * batch + 64 * column + row - 100_001

    expected = [sentinel] * buffer_size
    for split in range(splits):
        for batch in range(batches):
            for column in range(n):
                for row in range(m):
                    offset = split * plane + batch * batch_d + column * stride_d + row
                    expected[offset] = partial(split, batch, row, column)

    for round_robin in (False, True):
        output = (ct.c_float * len(expected))(*([sentinel] * len(expected)))
        args = ct.create_string_buffer(176)
        packed_gsu = splits | (0x4000 if round_robin else 0)
        struct.pack_into("<8I", args, 0, 0, packed_gsu, 1, 4 * splits * batches,
                         m, n, batches, 160)
        struct.pack_into("<ffQQ4I", args, 64, 7.0, 5.0, ct.addressof(output),
                         ct.addressof(direct_input), stride_d, batch_d, stride_c, batch_c)
        struct.pack_into("<QQIIffI", args, 104, ct.addressof(scale), ct.addressof(bias),
                         0, 0, 0.0, 0.0, 5)

        for batch in range(batches):
            for split in range(splits):
                for tile_y in range(2):
                    raw_y = 2 * split + tile_y if round_robin else tile_y * splits + split
                    for tile_x in range(2):
                        group = 2 * (2 * splits * batch + raw_y) + tile_x
                        for workitem in range(256):
                            wave, lane = divmod(workitem, 64)
                            row = 32 * tile_x + 16 * (wave % 2) + lane % 16
                            column = 32 * tile_y + 16 * (wave // 2) + 4 * (lane // 16)
                            values = vector(*(partial(split, batch, row, column + i)
                                              for i in range(4)))
                            assert store(args, group, workitem, values)

        for offset, (actual, wanted) in enumerate(zip(output, expected)):
            assert actual == wanted, (round_robin, offset, actual, wanted)
        assert all(value == 123.0 for value in direct_input)
