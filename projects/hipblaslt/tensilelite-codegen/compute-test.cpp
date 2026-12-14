// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "compute.hpp"
#include "output-setup-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

using namespace tensilelite::codegen;
using Catch::Matchers::Message;
namespace model = tensilelite::test::output_setup;

namespace {
constexpr auto scalar(register_index index, register_count count = register_count{1}) {
    return make_scalar_register_operand(index, count);
}

constexpr auto vector(register_index index, register_count count = register_count{1}) {
    return make_vector_register_operand(index, count);
}

constexpr mfma_tile tile{
    .reduction=scalar(register_index{68}),
    .m=scalar(register_index{20}), .n=scalar(register_index{21}), .k=scalar(register_index{22}),
    .address_a=scalar(register_index{24}, register_count{2}), .address_b=scalar(register_index{26}, register_count{2}),
    .stride_a_m=scalar(register_index{28}), .stride_b_k=scalar(register_index{29}), .one=scalar(register_index{69})};

constexpr compute_registers roles{
    .serial=vector(register_index{0}), .row=vector(register_index{1}), .column=vector(register_index{2}),
    .lane_k=vector(register_index{3}), .coordinate_temp=vector(register_index{4}), .element_k=vector(register_index{7}),
    .address=vector(register_index{8}, register_count{2}), .address_scratch=vector(register_index{10}, register_count{2}),
    .halves=vector(register_index{18}, register_count{4}), .packed_a=vector(register_index{14}, register_count{2}),
    .packed_b=vector(register_index{16}, register_count{2}), .exec_outer=scalar(register_index{70}, register_count{2}),
    .exec_inner=scalar(register_index{72}, register_count{2}), .workgroup_scratch=scalar(register_index{74}),
    .accumulator_first=0};

std::string assembly(const instruction_sequence& sequence) {
    std::ostringstream text;
    text << sequence;
    return text.str();
}
}

TEST_CASE("MFMA compute rejects register bindings that cannot encode or preserve operands", "[isolated-unit][compute]") {
    auto bindings = roles;
    auto inputs = tile;
    const char* diagnostic = nullptr;
    SECTION("A vector role cannot occupy an SGPR") {
        bindings.serial = scalar(register_index{0});
        diagnostic = "MFMA vector role shape";
    }
    SECTION("An EXEC save pair must be even aligned") {
        bindings.exec_inner = scalar(register_index{73}, register_count{2});
        diagnostic = "MFMA saved-exec role shape";
    }
    SECTION("The uniform scratch must be a single SGPR") {
        bindings.workgroup_scratch = scalar(register_index{74}, register_count{2});
        diagnostic = "MFMA workgroup scratch shape";
    }
    SECTION("A matrix dimension must be a single SGPR") {
        inputs.k = vector(register_index{22});
        diagnostic = "MFMA scalar input shape";
    }
    SECTION("A base address must hold 64 bits") {
        inputs.address_a = scalar(register_index{24});
        diagnostic = "MFMA base address shape";
    }
    SECTION("Two live clobbers cannot use the same VGPR") {
        bindings.address_scratch = vector(register_index{2}, register_count{2});
        diagnostic = "MFMA clobber roles overlap";
    }
    SECTION("Saving EXEC cannot overwrite the dimension inputs") {
        bindings.exec_inner = scalar(register_index{20}, register_count{2});
        diagnostic = "MFMA clobber overlaps input";
    }
    SECTION("Four accumulators cannot start three registers from the end") {
        bindings.accumulator_first = prototype_register_bound-3;
        diagnostic = "prototype MFMA accumulator bound";
    }
    REQUIRE_THROWS_MATCHES(validate_compute(inputs, bindings), std::invalid_argument, Message(diagnostic));
}

TEST_CASE("MFMA reduction skips empty K and consumes the last 16-element block once", "[isolated-unit][compute]") {
    auto bindings = roles;
    bindings.accumulator_first = prototype_register_bound-4;
    const auto effects = compute_effects(bindings, tile);
    CHECK(effects.accumulator_first == 124);
    CHECK(effects.accumulator_count == 4);
    CHECK((effects.writes_vcc && effects.writes_scc && effects.writes_exec));
    CHECK((effects.reads_global && !effects.writes_global));

    const auto text = assembly(reduction(tile, bindings, "partial"));
    CHECK(text.starts_with(
        "  v_accvgpr_write_b32 acc124, 0\n"
        "  v_accvgpr_write_b32 acc125, 0\n"
        "  v_accvgpr_write_b32 acc126, 0\n"
        "  v_accvgpr_write_b32 acc127, 0\n"
        "  s_mov_b32 s68, 0\n  s_cmp_eq_u32 s22, 0\n  s_cbranch_scc1 partial_end\n"
        "partial_loop:\n  s_sub_u32 s74, s22, s68\n"));
    CHECK(text.ends_with(
        "  v_mfma_f32_16x16x16_f16 acc[124:127], v[16:17], v[14:15], acc[124:127]\n"
        "  s_cmp_le_u32 s74, 16\n  s_cbranch_scc1 partial_end\n"
        "  s_add_u32 s68, s68, 16\n  s_branch partial_loop\npartial_end:\n"));
}

TEST_CASE("Each MFMA half load clips on its tensor dimension and residual K", "[isolated-unit][compute]") {
    const bool side_a = GENERATE(true, false);
    const unsigned component = GENERATE(0, 3);
    CAPTURE(side_a, component);
    const auto text = assembly(mfma_input(tile, roles, side_a, component));
    const auto edge = side_a ? "v1, s20" : "v2, s21";
    const std::string half = "v" + std::to_string(18+component);

    CHECK(text.starts_with(
        "  v_add_u32 v7, " + std::to_string(component) + ", v3\n  v_mov_b32 " + half + ", 0\n"
        "  v_cmp_lt_u32 vcc, " + edge + "\n  s_and_saveexec_b64 s[70:71], vcc\n"
        "  v_cmp_lt_u32 vcc, v7, s74\n  s_and_saveexec_b64 s[72:73], vcc\n"));
    const auto stride = side_a ? "  v_mul_lo_u32 v10, s28, v1\n" : "  v_mul_lo_u32 v10, s29, v7\n";
    CHECK(text.find(stride) != std::string::npos);
    CHECK(text.ends_with("  flat_load_ushort " + half + ", v[8:9]\n"
        "  s_mov_b64 exec, s[72:73]\n  s_mov_b64 exec, s[70:71]\n"));
}

TEST_CASE("Four halves pack into consecutive little-endian MFMA source words", "[isolated-unit][compute]") {
    CHECK(assembly(pack_half_quad(roles.packed_a, roles.halves)) ==
        "  v_lshlrev_b32 v19, 16, v19\n  v_or_b32 v14, v18, v19\n"
        "  v_lshlrev_b32 v21, 16, v21\n  v_or_b32 v15, v20, v21\n");

    SECTION("A single VGPR cannot hold four halves") {
        REQUIRE_THROWS_MATCHES((void)pack_half_quad(roles.row, roles.halves),
            std::invalid_argument, Message("packed MFMA input register shape or overlap"));
    }
    SECTION("The two output words cannot overwrite a live source half") {
        REQUIRE_THROWS_MATCHES((void)pack_half_quad(vector(register_index{17}, register_count{2}), roles.halves),
            std::invalid_argument, Message("packed MFMA input register shape or overlap"));
    }
}

TEST_CASE("MFMA lane coordinates choose a wave quadrant and four K elements", "[isolated-unit][compute]") {
    using coordinates = std::array<unsigned, 3>;
    const auto& [lane, group_x, group_y, expected] =
        GENERATE(Catch::Generators::table<unsigned, unsigned, unsigned, coordinates>({
            {0,   0, 0, {0, 0, 0}},
            {15,  0, 0, {15, 15, 0}},
            {16,  0, 0, {0, 0, 4}},
            {63,  1, 3, {47, 111, 12}},
            {64,  1, 3, {48, 96, 0}},
            {128, 1, 3, {32, 112, 0}},
            {255, 1, 3, {63, 127, 12}},
        }));
    CAPTURE(lane, group_x, group_y);
    constexpr auto wg_x = scalar(register_index{2}), wg_y = scalar(register_index{3});
    reference_instructions instructions;
    instructions.sequence = tile_coordinates(roles, wg_x, wg_y);
    instructions.styles.resize(instructions.sequence.nodes().size());
    const kernel_assembly code{{std::move(instructions)}};
    model::instruction_machine machine;
    machine.reg(roles.serial) = lane;
    machine.reg(wg_x) = group_x;
    machine.reg(wg_y) = group_y;
    machine.run(model::program{code});
    CHECK(coordinates{machine.reg(roles.row), machine.reg(roles.column), machine.reg(roles.lane_k)} == expected);
}

TEST_CASE("Instruction sequences reject self append", "[isolated-unit]") {
    instruction_sequence sequence;
    sequence.emit("s_endpgm");
    REQUIRE_THROWS_AS(sequence.append(sequence), std::invalid_argument);
}
