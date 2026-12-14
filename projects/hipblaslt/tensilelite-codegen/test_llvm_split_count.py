# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Verify the exact gfx950 split-count instructions against independent unsigned arithmetic."""
import argparse
import re
import struct
import subprocess
from tempfile import TemporaryDirectory
from pathlib import Path
from random import Random

BEGIN = ".Ltl_split_count_begin:"
END = ".Ltl_split_count_end:"
READONLY = frozenset(("s27", "s46", "s6"))
INPUTS = ("s27", "s46", "s6", "s7")
OUTPUTS = ("s12", "s13", "s7")
SCRATCH = ("s72", "s73", "s74", "s75", "s16", "s17", "v6")
WORD = 0xffffffff
DEPTH_U = 32
GSU_MASK = 0xfff


def u32(value):
    return value & WORD


def signed(value):
    return value if value < 0x80000000 else value - 0x100000000


def f32(word):
    return struct.unpack("<f", struct.pack("<I", word))[0]


def f32_bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def split_region(assembly):
    start = re.search(r"(?m)^[ \t]*" + re.escape(BEGIN) + r"[ \t]*$", assembly)
    end = re.search(r"(?m)^[ \t]*" + re.escape(END) + r"[ \t]*$", assembly)
    if not start or not end or start.end() >= end.start():
        raise ValueError("Expected a marked LLVM K0 split-count fragment")
    return assembly[start.end():end.start()]


def decode_operand(token, allowed):
    if token in allowed:
        return (token,)
    pair = re.fullmatch(r"([sv])\[(\d+):(\d+)\]", token)
    if pair:
        bank, low, high = pair.groups()
        registers = ("".join((bank, low)), "".join((bank, high)))
        if int(high) != int(low) + 1 or not all(register in allowed for register in registers):
            raise ValueError(f"unexpected register pair {token}")
        return registers
    try:
        return int(token, 0)
    except ValueError as error:
        raise ValueError(f"invalid operand {token!r}, outside the split-count register contract") from error


def read(state, value):
    if isinstance(value, int):
        return value
    if len(value) == 1:
        return state[value[0]]
    lo, hi = value
    return state[lo] | (state[hi] << 32)


def write(state, registers, value):
    for offset, register in enumerate(registers):
        state[register] = u32(value >> (32 * offset))


# CDNA4 ISA, V_RCP_IFLAG_F32 uses 1.0F / input for integer division.
# Binary32 operations model one active lane with uniform split-count inputs.
F32_OPS = {
    "v_cvt_f32_u32": lambda values: f32_bits(values[0]),
    "v_rcp_iflag_f32": lambda values: f32_bits(1.0 / f32(values[0])),
    "v_mul_f32": lambda values: f32_bits(f32(values[0]) * f32(values[1])),
    "v_cvt_u32_f32": lambda values: min(WORD, max(0, int(f32(values[0])))),
}
COMPARISONS = {
    "eq": lambda left, right: left == right,
    "lg": lambda left, right: left != right,
    "ge": lambda left, right: left >= right,
    "gt": lambda left, right: left > right,
    "le": lambda left, right: left <= right,
    "lt": lambda left, right: left < right,
}
OPERANDS = {
    **dict.fromkeys(("s_mov_b32", "s_mov_b64", "v_mov_b32", "v_readfirstlane_b32"), 2),
    **dict.fromkeys(("s_add_i32", "s_sub_i32", "s_add_u32", "s_addc_u32", "s_sub_u32",
                     "s_mul_i32", "s_mul_hi_u32", "s_and_b32", "s_or_b32", "s_xor_b32",
                     "s_lshr_b32", "s_lshl_b32", "s_cselect_b32", "s_cselect_b64"), 3),
    **{opcode: 2 if opcode != "v_mul_f32" else 3 for opcode in F32_OPS},
    "s_nop": 1,
}
BRANCH_OPS = frozenset(("s_branch", "s_cbranch_scc0", "s_cbranch_scc1"))


def decode(source, scratch):
    allowed = set(INPUTS) | set(OUTPUTS) | set(scratch)
    labels = {END.removesuffix(":"): None}
    instructions = []
    for line in source.splitlines():
        line = re.split(r";|//", line, maxsplit=1)[0].strip()
        if not line:
            continue
        if line.endswith(":"):
            label = line.removesuffix(":")
            if label in labels:
                raise ValueError(f"duplicate LLVM label {label}")
            labels[label] = len(instructions)
            continue
        # LLVM separates opcode and operands with tabs on some builds.
        opcode, *argument_parts = line.split(maxsplit=1)
        arg_text = argument_parts[0] if argument_parts else ""
        opcode = re.sub(r"_e(?:32|64)$", "", opcode)
        tokens = [token.strip() for token in arg_text.split(",")]
        if opcode in BRANCH_OPS:
            if len(tokens) != 1:
                raise ValueError(f"invalid branch: {line}")
            instructions.append((opcode, tokens[0]))
            continue
        comparison = re.fullmatch(r"s_cmp_(eq|lg|ge|gt|le|lt)_[ui](?:32|64)", opcode)
        count = 2 if comparison else OPERANDS.get(opcode)
        if count is None or count != len(tokens):
            raise ValueError(f"unknown or invalid split-count instruction: {line}")
        operands = [decode_operand(token, allowed) for token in tokens]
        if opcode != "s_nop" and not comparison:
            destination = operands[0]
            if not isinstance(destination, tuple) or READONLY.intersection(destination):
                raise ValueError(f"invalid LLVM destination: {line}")
        instructions.append((opcode, operands))
    labels[END.removesuffix(":")] = len(instructions)
    for opcode, operands in instructions:
        if opcode in BRANCH_OPS and operands not in labels:
            raise ValueError(f"branch escapes the split-count fragment: {operands}")
    return instructions, labels


def execute(instructions, labels, state):
    scc = None
    pc = 0
    for _ in range(3 * len(instructions)):
        if pc == len(instructions):
            return state
        opcode, operands = instructions[pc]
        pc += 1
        if opcode in BRANCH_OPS:
            if opcode != "s_branch" and scc is None:
                raise ValueError("split-count reads SCC before defining it")
            if opcode == "s_branch" or bool(scc) == opcode.endswith("1"):
                pc = labels[operands]
            continue
        if opcode == "s_nop":
            continue
        if opcode.startswith("s_cmp_"):
            comparator = COMPARISONS[opcode.split("_")[2]]
            values = [read(state, operand) for operand in operands]
            if opcode.endswith("i32"):
                values = [signed(u32(value)) for value in values]
            else:
                mask = WORD if opcode.endswith("32") else 0xffffffffffffffff
                values = [value & mask for value in values]
            scc = comparator(*values)
            continue
        destination, *sources = operands
        if opcode.startswith("s_cselect"):
            if scc is None:
                raise ValueError("split-count reads SCC before defining it")
            write(state, destination, read(state, sources[0] if scc else sources[1]))
            continue
        values = [read(state, operand) for operand in sources]
        if opcode in F32_OPS:
            result = F32_OPS[opcode](values)
        elif opcode in ("s_mov_b32", "s_mov_b64", "v_mov_b32", "v_readfirstlane_b32"):
            result = values[0]
        else:
            left, right = map(u32, values)
            if opcode in ("s_add_u32", "s_addc_u32"):
                if opcode == "s_addc_u32" and scc is None:
                    raise ValueError("split-count reads SCC before defining it")
                result = left + right + (int(scc) if opcode == "s_addc_u32" else 0)
                scc = result > WORD
            elif opcode == "s_sub_u32":
                result = left - right
                scc = result < 0
            elif opcode in ("s_add_i32", "s_sub_i32"):
                correction = signed(right) if opcode == "s_add_i32" else -signed(right)
                result = signed(left) + correction
                scc = not -0x80000000 <= result <= 0x7fffffff
            elif opcode in ("s_mul_i32", "s_mul_hi_u32"):
                result = (left * right) >> (32 if opcode == "s_mul_hi_u32" else 0)
            else:
                result = {
                    "s_and_b32": lambda: left & right,
                    "s_or_b32": lambda: left | right,
                    "s_xor_b32": lambda: left ^ right,
                    "s_lshl_b32": lambda: left << (right & 31),
                    "s_lshr_b32": lambda: left >> (right & 31),
                }[opcode]()
                scc = u32(result) != 0
        write(state, destination, result)
    raise ValueError("split-count control flow did not finish")


def cases():
    random = Random(0x11A)
    highest = WORD // DEPTH_U
    tiles_for = (0, 1, 2, 31, 32, 63, 64, (1 << 24) - 1, 1 << 24, (1 << 24) + 1, highest)
    for splits in (1, 2, 3, 7, 31, 32, 63, 64, 255, 256, 1009, 2047, 2048, 4095):
        dividend_tiles = (*tiles_for, splits - 1, splits, splits + 1)
        for tiles in dividend_tiles:
            for offset in (0, 1, DEPTH_U - 1):
                remainder = tiles % splits
                for index in sorted({0, splits - 1, min(remainder, splits - 1), max(0, remainder - 1)}):
                    flags = random.getrandbits(32) & ~GSU_MASK
                    yield tiles * DEPTH_U + offset, splits | flags, index, random.getrandbits(32)
    for splits in range(1, GSU_MASK + 1):
        yield WORD, splits, splits - 1, 0
        rank = (highest // splits) * splits - 1
        yield rank * DEPTH_U + 7, splits | 0x8000, 0, 0
    for _ in range(4096):
        splits = random.randrange(1, GSU_MASK + 1)
        flags = random.getrandbits(32) & ~GSU_MASK
        yield random.getrandbits(32), splits | flags, random.randrange(splits), random.getrandbits(32)


def verify(assembly, scratch):
    instructions, labels = decode(split_region(assembly), scratch)
    checked = 0
    for sample in cases():
        effective_k, packed_gsu, index, old_remainder = sample
        splits = packed_gsu & GSU_MASK
        quotient, remainder = divmod(effective_k // DEPTH_U, splits)
        count = quotient + (index < remainder)
        expected = (count, count, remainder if splits != 1 else old_remainder)
        try:
            state = execute(instructions, labels, dict(zip(INPUTS, sample)))
            observed = tuple(state[register] for register in OUTPUTS)
        except (ValueError, KeyError) as error:
            raise ValueError(f"LLVM split-count failed for input {sample}") from error
        if observed != expected:
            raise ValueError(f"LLVM split-count input {sample} produced {observed}; expected {expected}")
        checked += 1
    return len(instructions), checked



def compare_retained_assembly(reference, candidate):
    start_marker = "/* declare loop num iterations */\n"
    end_marker = "// copy loop counter\n"
    if reference.count(start_marker) != 1 or reference.count(end_marker) != 1:
        raise ValueError("K0 reference has unexpected split-count boundaries")
    prefix = reference[:reference.index(start_marker)]
    end = reference.index(end_marker, len(prefix)) + len(end_marker)
    suffix = reference[end:]
    if not candidate.startswith(prefix) or not candidate.endswith(suffix):
        raise ValueError("K0 changed outside its split-count region")
    region = candidate[len(prefix):-len(suffix)].strip().splitlines()
    if not region or region[0] != BEGIN or region[-1] != END:
        raise ValueError("LLVM split-count fragment does not fill the reference region")


def verify_checker_rejects_mutations(source):
    mutations = [
        (source.replace(END, f"s_mov_b32 s13, 0\n{END}", 1), "produced"),
        (source.replace(BEGIN, f"{BEGIN}\ns_mov_b32 s27, 0", 1), "invalid LLVM destination"),
        (source.replace(BEGIN, f"{BEGIN}\ns_mov_b32 s77, 0", 1), "outside the split-count register contract"),
        (source.replace(BEGIN, f"{BEGIN}\ns_sleep 0", 1), "unknown or invalid"),
        (source.replace(BEGIN, f"{BEGIN}\ns_branch other_kernel", 1), "branch escapes"),
    ]
    for mutated, diagnostic in mutations:
        try:
            verify(mutated, SCRATCH)
        except ValueError as error:
            if diagnostic not in str(error):
                raise
        else:
            raise ValueError(f"split-count checker accepted a mutation expecting {diagnostic!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    args = parser.parse_args()
    with TemporaryDirectory(prefix="llvm-split-count-") as directory:
        output = Path(directory) / "k0.s"
        subprocess.run([args.program, "--emit-config", "k0", "--output", output], check=True)
        assembly = output.read_text()
    compare_retained_assembly(args.reference.read_text(), assembly)
    instructions, checks = verify(assembly, SCRATCH)
    verify_checker_rejects_mutations(assembly)
    print(f"{instructions} emitted instructions passed {checks} CPU-model checks and five negative checks")


if __name__ == "__main__":
    main()
