// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-output-shift.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app = tensilelite::app;
using namespace tensilelite::test::typed_assembly;
using word = std::uint32_t;
using codegen::instruction_operand;
using codegen::register_operand;

constexpr std::string_view shift_prefix = "label_ShiftVectorComponents1_GLVW";
const auto shift_done = std::string(shift_prefix) + "0";

std::string shift_path(unsigned remainder) {
    return std::string(shift_prefix) + std::to_string(remainder) + "_BM0_VW0";
}

struct lane_dispatch {
    std::size_t pc;
    word block;
};

// The remainder and table decisions are wave uniform in the single-wave K1
// profile. Interpret the emitted arithmetic and compares for one lane; the
// lane-specific block is the input to the permutation's exec mask.
lane_dispatch dispatch(const program& code, word extent_n, word group_n, word serial) {
    std::map<unsigned, word> scalars{{3, group_n}, {25, extent_n}}, vectors{{27, serial}};
    bool vcc = false;
    const auto put = [&](const instruction_operand& arg, word value) {
        const auto operand = std::get<register_operand>(arg);
        REQUIRE(operand.bank == codegen::operand_bank::vector);
        vectors.insert_or_assign(operand.first, value);
    };
    const auto read = [&](const instruction_operand& arg) -> word {
        if (const auto* immediate = std::get_if<std::int64_t>(&arg)) return static_cast<word>(*immediate);
        const auto operand = std::get<register_operand>(arg);
        return (operand.bank == codegen::operand_bank::scalar ? scalars : vectors).at(operand.first);
    };
    const auto pred = [&](const instruction_operand& arg, bool value) {
        if (const auto* reg = std::get_if<register_operand>(&arg)) scalars.insert_or_assign(reg->first, value);
        else {
            REQUIRE(std::get<std::string>(arg) == "vcc");
            vcc = value;
        }
    };

    std::size_t pc = 0;
    for (auto remaining = code.ops.size(); remaining > 0; --remaining) {
        if (pc == code.ops.size() || code.ops.at(pc).opcode() == "s_mov_b32")
            return {pc, vectors.at(6)};
        const auto& op = code.ops.at(pc++);
        const auto& name = op.opcode();
        const auto get = [&](std::size_t i) { return read(op.arg(i)); };
        const auto set = [&](word value) { put(op.arg(0), value); };

        CAPTURE(name);
        if (name == "s_branch" || (name == "s_cbranch_vccnz" && vcc)) {
            if (op.token(0) == shift_done) return {code.ops.size(), vectors.at(6)};
            pc = code.label(op.token(0));
        } else if (name == "s_cbranch_vccnz") continue;
        else if (name == "v_mov_b32") set(get(1));
        else if (name == "v_mul_i32_i24") set(get(1) * get(2));
        else if (name == "v_add_co_u32") set(get(2) + get(3));
        else if (name == "v_sub_u32") set(get(1) - get(2));
        else if (name == "v_and_b32") set(get(1) & get(2));
        else if (name == "v_lshlrev_b32") set(get(2) << (get(1) & 31));
        else if (name == "v_lshrrev_b32") set(get(2) >> (get(1) & 31));
        else if (name == "v_cmp_lt_u32") pred(op.arg(0), get(1) < get(2));
        else if (name == "v_cmp_eq_u32") pred(op.arg(0), get(1) == get(2));
        else if (name == "v_cndmask_b32") set(get(get(3) ? 2 : 1));
        else FAIL("Unexpected instruction in shift dispatch");
    }
    FAIL("Shift dispatch did not reach a permutation or the join");
    return {};
}

struct edge_case {
    unsigned n, group, row, remainder, first_source_row;
    unsigned accumulator_base = 8;
};

} // namespace

TEST_CASE("K1 shift leaves full read vectors alone", "[isolated-unit][k1][output-shift]") {
    const auto [n, group] = GENERATE(std::pair{16u, 0u}, std::pair{35u, 1u}, std::pair{24u, 1u});
    CAPTURE(n, group);
    const auto assembly = app::emit_k1_output_shift({0, 4});
    const program code{assembly};
    // The middle group of a 35-row output is a full tile; the last group
    // of a 24-row output has one complete eight-row read.
    CHECK(dispatch(code, n, group, 0).pc == code.ops.size());
    CHECK(dispatch(code, n, group, 63).pc == code.ops.size());
}

TEST_CASE("K1 shift takes the matching edge path and reads the valid rows of the shifted load",
          "[isolated-unit][k1][output-shift]") {
    const auto test = GENERATE(
        edge_case{17, 1, 0, 1, 7}, edge_case{18, 1, 0, 2, 6},
        edge_case{27, 1, 8, 3, 13}, edge_case{20, 1, 0, 4, 4},
        edge_case{29, 1, 8, 5, 11}, edge_case{22, 1, 0, 6, 2},
        edge_case{31, 1, 8, 7, 9, 124});
    CAPTURE(test.n, test.row, test.remainder);
    // 124 is the base of the last aligned four-register block.
    const auto assembly = app::emit_k1_output_shift({test.accumulator_base, 4});
    const program code{assembly};

    const auto path = dispatch(code, test.n, test.group, test.row);
    REQUIRE(path.pc == code.label(shift_path(test.remainder)));
    CHECK(path.block == 0);
    // The other vector in the same MFMA column is masked off.
    CHECK(dispatch(code, test.n, test.group, test.row ^ 8).block != 0);

    const auto& ops = code.ops;
    check_op(ops.at(path.pc), "s_mov_b32", {sgpr(12), std::int64_t{0}});
    check_op(ops.at(path.pc + 1), "v_cmpx_eq_u32", {sgpr(12, 2), vgpr(6), sgpr(12)});
    check_op(ops.at(path.pc + 2), "v_and_b32", {vgpr(0), std::int64_t{63}, vgpr(27)});
    check_op(ops.at(path.pc + 3), "v_lshlrev_b32", {vgpr(0), std::int64_t{2}, vgpr(0)});

    for (unsigned column = 0; column < 4; ++column) {
        CAPTURE(column);
        const auto acc = "acc" + std::to_string(test.accumulator_base + column);
        const auto read = path.pc + 4 + 5 * column;
        check_op(ops.at(read), "v_accvgpr_read_b32", {vgpr(7), acc});
        check_op(ops.at(read + 1), "s_nop", {std::int64_t{1}});
        const auto offset = 4 * (test.first_source_row - test.row);
        check_memory(ops.at(read + 2), "ds_bpermute_b32", {vgpr(7), vgpr(0), vgpr(7)}, offset);
        check_op(ops.at(read + 3), "s_waitcnt", {std::int64_t{0}});
        check_op(ops.at(read + 4), "v_accvgpr_write_b32", {acc, vgpr(7)});
    }

    const auto restore = path.pc + 24;
    check_op(ops.at(restore), "s_mov_b64", {sgpr(12, 2), std::string{"0xFFFFFFFFFFFFFFFF"}});
    check_op(ops.at(restore + 1), "s_or_saveexec_b64", {std::string{"vcc"}, sgpr(12, 2)});
    check_op(ops.at(restore + 2), "s_branch", {shift_done});
}

TEST_CASE("K1 shift rejects accumulators that cannot represent four aligned M elements",
          "[isolated-unit][k1][output-shift]") {
    using Catch::Matchers::Message;
    const auto range = GENERATE(codegen::accumulator_range{0, 0}, codegen::accumulator_range{0, 3},
        codegen::accumulator_range{0, 5}, codegen::accumulator_range{1, 4}, codegen::accumulator_range{128, 4});
    CAPTURE(range.first, range.width);
    REQUIRE_THROWS_MATCHES(app::emit_k1_output_shift(range), std::invalid_argument,
        Message("K1 shifted output accumulators"));
}
