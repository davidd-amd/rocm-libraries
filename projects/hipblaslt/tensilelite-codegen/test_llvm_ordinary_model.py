# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

import argparse
import ctypes as ct
from dataclasses import dataclass
from pathlib import Path
import struct
import subprocess
import tempfile

from test_llvm_k0_workspace import check_workspace
from test_llvm_k0_split import check_split
from test_llvm_lds_reduction import check_lds_reduction, check_lds_ir


@dataclass(frozen=True)
class Case:
    m: int
    n: int
    k: int
    batches: int
    alpha: float = 1.0
    beta: float = 0.0
    activation: int = 0
    bias_type: int | None = None
    scale: bool = False


def half_bits(value):
    return struct.unpack("<H", struct.pack("<e", value))[0]


def bfloat16_bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0] >> 16


def bfloat16_rounded_bits(value):
    bits = struct.unpack("<I", struct.pack("<f", value))[0]
    upper, remainder = divmod(bits, 0x10000)
    if (bits & 0x7fffffff) > 0x7f800000:
        return upper | 0x40
    rounds_up = remainder > 0x8000 or (remainder == 0x8000 and upper % 2 == 1)
    return upper + rounds_up


class Matrices:
    def __init__(self, case, *, operand_alignments=(1, 1), cd_format="f32", ab_is_bf16=False,
                 b_k_contiguous=False):
        self.case = case
        self.ab_is_bf16 = ab_is_bf16
        self.cd_storage = ct.c_float if cd_format == "f32" else ct.c_uint16
        self.encode_cd = {"f32": float, "f16": half_bits, "bf16": bfloat16_rounded_bits}[cd_format]
        align_a, align_b = operand_alignments

        def round_up(elements, alignment):
            return (elements + alignment - 1) // alignment * alignment

        self.sa = round_up(case.k + 3, align_a)
        b_inner, b_outer = (case.k, case.n) if b_k_contiguous else (case.n, case.k)
        self.sb = round_up(b_inner + 2, align_b)
        self.sc = case.m + 5
        self.sd = case.m + 7
        self.ba = round_up(self.sa * case.m + 11, align_a)
        self.bb = round_up(self.sb * b_outer + 13, align_b)
        self.bc = self.sc * case.n + 17
        self.bd = self.sd * case.n + 19
        self.bias_stride = case.m + 23
        self.a = (ct.c_uint16 * (self.ba * case.batches))()
        self.b = (ct.c_uint16 * (self.bb * case.batches))()
        self.c = (self.cd_storage * (self.bc * case.batches))()
        self.d = (self.cd_storage * (self.bd * case.batches))()
        self.scale = (ct.c_float * case.m)(
            *(0.5 if row % 2 else 2.0 for row in range(case.m)))
        encode_bias = {4: half_bits, 7: bfloat16_bits}.get(case.bias_type)
        bias_type = ct.c_uint16 if encode_bias else ct.c_float
        self.bias = (bias_type * (self.bias_stride * case.batches))()
        encode_ab = bfloat16_bits if ab_is_bf16 else half_bits
        # Nonzero padding catches loads that escape the logical matrix bounds.
        for i in range(len(self.a)):
            self.a[i] = encode_ab(31)
        for i in range(len(self.b)):
            self.b[i] = encode_ab(-29)
        for i in range(len(self.d)):
            self.d[i] = self.encode_cd(12345)
        for batch in range(case.batches):
            for row in range(case.m):
                bias = self.bias_value(batch, row)
                self.bias[batch * self.bias_stride + row] = (
                    encode_bias(bias) if encode_bias else bias)
                for k in range(case.k):
                    self.a[batch * self.ba + row * self.sa + k] = encode_ab(
                        self.a_value(batch, row, k))
            for k in range(case.k):
                for column in range(case.n):
                    b_index = column * self.sb + k if b_k_contiguous else k * self.sb + column
                    self.b[batch * self.bb + b_index] = encode_ab(self.b_value(batch, k, column))
            for column in range(case.n):
                for row in range(case.m):
                    self.c[batch * self.bc + column * self.sc + row] = self.encode_cd(
                        self.c_value(batch, row, column))

    def a_value(self, batch, row, k):
        value = (7 * batch + 3 * row + k) % 9 - 4
        return value + 0.1875 if self.ab_is_bf16 else value

    def b_value(self, batch, k, column):
        value = (5 * batch + 4 * k + 3 * column) % 11 - 5
        return 0.5 * value - 0.125 if self.ab_is_bf16 else value

    @staticmethod
    def c_value(batch, row, column):
        return (3 * batch + column + 2 * row) % 7 - 3

    def bias_value(self, batch, row):
        value = (2 * batch + row) % 5 - 2
        return value * 0.625 if self.case.bias_type == 7 else value

    def packed_args(self, workgroups, gsu=1, pointer_array=False):
        case = self.case
        result = ct.create_string_buffer(176)
        a_ptr = ct.addressof(self.a) if case.alpha and case.k else 0
        b_ptr = ct.addressof(self.b) if case.alpha and case.k else 0
        c_ptr = ct.addressof(self.c) if case.beta else 0
        # The independent offsets here come from the captured K0 argument table.
        header = (3 << 30) if pointer_array else 0
        struct.pack_into("<8I", result, 0, header, gsu, 0, workgroups,
                         case.m, case.n, case.batches, case.k)
        struct.pack_into("<QQ4Iff", result, 32, a_ptr, b_ptr, self.sa, self.ba,
                         self.sb, self.bb, case.alpha, case.beta)
        struct.pack_into("<QQ4I", result, 72, ct.addressof(self.d), c_ptr,
                         self.sd, self.bd, self.sc, self.bc)
        struct.pack_into("<QQIIffI", result, 104,
                         ct.addressof(self.scale) if case.scale else 0,
                         ct.addressof(self.bias) if case.bias_type is not None else 0,
                         case.bias_type or 0, self.bias_stride, 0.0, 0.0,
                         case.activation)
        if pointer_array:
            tables = []
            cd_bytes = ct.sizeof(self.cd_storage)
            specifications = (
                (72, 92, 140, ct.addressof(self.d), self.bd * cd_bytes, 12),
                (80, 100, 148, c_ptr, self.bc * cd_bytes, 16),
                (32, 52, 156, a_ptr, self.ba * 2, 4),
                (40, 60, 164, b_ptr, self.bb * 2, 8),
            )
            for slot, stride_slot, offset_slot, base, stride, offset in specifications:
                if base:
                    table = (ct.c_uint64 * case.batches)(
                        *(base + batch * stride - offset for batch in range(case.batches)))
                    tables.append(table)
                    struct.pack_into("<Q", result, slot, ct.addressof(table))
                    struct.pack_into("<Q", result, offset_slot, offset)
                struct.pack_into("<I", result, stride_slot, 0)
            result.tables = tables
        return result

    def check_output(self):
        case = self.case
        expected = [self.encode_cd(12345)] * len(self.d)
        for batch in range(case.batches):
            for column in range(case.n):
                for row in range(case.m):
                    product = sum(self.a_value(batch, row, k) *
                                  self.b_value(batch, k, column) for k in range(case.k))
                    value = case.alpha * product
                    if case.scale:
                        value *= self.scale[row]
                    value += case.beta * self.c_value(batch, row, column)
                    if case.bias_type is not None:
                        value += self.bias_value(batch, row)
                    if case.activation == 5:
                        value = max(0, value)
                    expected[batch * self.bd + column * self.sd + row] = self.encode_cd(value)
        actual = list(self.d)
        assert actual == expected, (
            case, next((i, found, want) for i, (found, want)
                       in enumerate(zip(actual, expected)) if found != want))


class Model:
    def __init__(self, library, name, tile):
        self.tile = tile
        self.workitems = (tile // 16) ** 2 * 64
        self.operands = getattr(library, f"ordinary_{name}_operands")
        self.operands.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.c_uint64,
                                  ct.POINTER(ct.c_uint32), ct.POINTER(ct.c_uint16)]
        self.operands.restype = ct.c_uint32
        self.output = getattr(library, f"ordinary_{name}_output")
        self.output.argtypes = [ct.c_void_p, ct.c_uint32, ct.c_uint32, ct.POINTER(ct.c_float)]
        self.output.restype = ct.c_uint32

    def check_gemm(self, case, pointer_array=False):
        matrices = Matrices(case)
        groups_m = (case.m + self.tile - 1) // self.tile
        groups_n = (case.n + self.tile - 1) // self.tile
        workgroups = groups_m * groups_n * case.batches
        args = matrices.packed_args(workgroups, pointer_array=pointer_array)
        for workgroup in range(workgroups):
            batch, group = divmod(workgroup, groups_m * groups_n)
            tile_y, tile_x = divmod(group, groups_m)
            acc = [[0.0] * 4 for _ in range(self.workitems)]
            for k_tile in range(0, max(case.k, 1), 16):
                values = []
                for thread in range(self.workitems):
                    lane = thread % 64
                    wave = thread // 64
                    wave_y, wave_x = divmod(wave, self.tile // 16)
                    row = tile_x * self.tile + 16 * wave_x + lane % 16
                    column_base = tile_y * self.tile + 16 * wave_y
                    column = column_base + lane % 16
                    inner = (lane // 16) * 4
                    coordinates = (ct.c_uint32 * 5)()
                    fetched = (ct.c_uint16 * 8)()
                    assert self.operands(args, workgroup, thread, k_tile, coordinates, fetched)
                    assert tuple(coordinates) == (batch, row, column, column_base + inner, inner)
                    a, b = [], []
                    for component in range(4):
                        k = k_tile + inner + component
                        a.append(matrices.a_value(batch, row, k)
                                 if case.alpha and k < case.k and row < case.m else 0)
                        b.append(matrices.b_value(batch, k, column)
                                 if case.alpha and k < case.k and column < case.n else 0)
                    result = struct.unpack("<8e", bytes(fetched))
                    assert result == tuple(a + b)
                    values.append(result)
                # Hardware packs four K elements per lane group. Model one
                # SourceSwap MFMA using the returned fragments from all lanes.
                for thread in range(self.workitems):
                    lane = thread % 64
                    wave_base = thread - lane
                    row = lane % 16
                    first_column = (lane // 16) * 4
                    for component in range(4):
                        column = first_column + component
                        acc[thread][component] += sum(
                            values[wave_base + 16 * group + row][k] *
                            values[wave_base + 16 * group + column][4 + k]
                            for group in range(4) for k in range(4))
            for thread, values in enumerate(acc):
                assert self.output(args, workgroup, thread, (ct.c_float * 4)(*values))
        matrices.check_output()

        # The launch guard must dispatch neither inputs nor stores outside
        # the accepted route, split count or batch.
        rejected = [(args, workgroups),
                    (matrices.packed_args(workgroups, gsu=0), 0)]
        for packet, workgroup in rejected:
            coordinates = (ct.c_uint32 * 5)(*([123] * 5))
            values = (ct.c_uint16 * 8)(*([456] * 8))
            assert not self.operands(packet, workgroup, 0, 0, coordinates, values)
            assert not self.output(packet, workgroup, 0, (ct.c_float * 4)(999, 999, 999, 999))
            assert tuple(coordinates) == (123,) * 5
            assert tuple(values) == (456,) * 8
        matrices.check_output()


def main():
    parser = argparse.ArgumentParser()
    for option in ("program", "llc", "linker"):
        parser.add_argument("--" + option, required=True, type=Path)
    parser.add_argument("--lds-pilot", action="store_true")
    parser.add_argument("--k0-wide-staging", action="store_true")
    parser.add_argument("--k0-wide-operand", choices=("both", "a", "b"), default="both")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="tl-llvm-ordinary-model-") as directory:
        work = Path(directory)
        host_ir = work / "model.ll"
        host_ir.write_bytes(subprocess.check_output([args.program]))
        obj, shared = work / "model.o", work / "model.so"
        subprocess.run([args.llc, "-O2", "-relocation-model=pic", "-filetype=obj",
                        host_ir, "-o", obj], check=True)
        subprocess.run([args.linker, "-shared", obj, "-o", shared], check=True)
        # Portable x86 lowering can use libc math and half-conversion helpers.
        ct.CDLL("libm.so.6", mode=ct.RTLD_GLOBAL)
        ct.CDLL("libgcc_s.so.1", mode=ct.RTLD_GLOBAL)
        library = ct.CDLL(str(shared))
        cases = [Case(32, 32, 32, 1), Case(35, 19, 33, 2, scale=True),
                 Case(17, 34, 17, 2, alpha=-1, beta=2, activation=5,
                      bias_type=4, scale=True),
                 Case(3, 7, 5, 1, alpha=-0.0, beta=1, bias_type=0),
                 Case(1, 1, 0, 2, beta=1)]
        for name, tile in (("k0", 32), ("16x16", 16)):
            model = Model(library, name, tile)
            for case in cases:
                model.check_gemm(case)
                if name == "k0":
                    model.check_gemm(case, pointer_array=True)
        check_workspace(library)
        check_split(library, lds=args.lds_pilot)
        if args.lds_pilot:
            check_lds_ir(subprocess.check_output([args.program, "--device-ir"], text=True),
                         wide_staging=args.k0_wide_operand if args.k0_wide_staging else None)
            check_lds_reduction(library, Case, Matrices, Model)
    print("15 AOT CPU GEMM cases matched the scalar oracle for inline and pointer-array launches")


if __name__ == "__main__":
    main()
