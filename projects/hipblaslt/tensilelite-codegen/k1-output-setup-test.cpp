// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-output-regions.hpp"
#include "typed-assembly-test-model.hpp"
#include "output-setup-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app = tensilelite::app;
namespace codegen = tensilelite::codegen;
using namespace tensilelite::test::output_setup;

struct expected_coordinates {
    std::array<u32, 2> mn, c_d_rows, lds_write_read;
    std::array<u32, 3> remap_m_n_and_local_n;
};

void check_lane(const program& code, u32 lane, const expected_coordinates& expected) {
    CAPTURE(lane);
    instruction_machine machine;
    machine.scalars.fill(0xbad00001);
    machine.vectors.fill(0xbad00002);
    const auto& in = app::k1_setup_detail::lane_inputs;
    machine.reg(in.serial.range) = lane;
    machine.reg(in.mapped_x.range) = 2;
    machine.reg(in.mapped_y.range) = 3;
    machine.reg(in.stride_c.range) = 37;
    machine.reg(in.stride_d.range) = 41;
    machine.reg(codegen::make_scalar_register_operand(codegen::register_index{9})) = 2; // log2(bytes per FP32 element).
    machine.run(code);

    const auto& o = app::k1_setup_detail::k1_lanes;
    const auto& r = app::k1_store_remap;
    REQUIRE(std::array{machine.reg(o.m), machine.reg(o.n)} == expected.mn);
    REQUIRE(std::array{machine.reg(o.c_row), machine.reg(o.d_row)} == expected.c_d_rows);
    REQUIRE(std::array{machine.reg(r.lds_write), machine.reg(r.lds_read)} == expected.lds_write_read);
    REQUIRE(std::array{machine.reg(r.global_m), machine.reg(r.global_n), machine.reg(r.local_n)}
            == expected.remap_m_n_and_local_n);
}

} // namespace

TEST_CASE("K1 setup maps accumulator and remap lanes to output coordinates", "[isolated-unit][k1-output-setup]") {
    const auto fragment = app::emit_k1_output_coordinates_after_shift();
    const program code(fragment);
    // Workgroup (2,3) begins at (32,48). C and D row offsets are local to
    // their descriptors. LDS has a 20-element pitch including padding.
    SECTION("An interior lane stages four M elements and reads a different pair for D") {
        check_lane(code, 5, {{32, 53}, {185, 205}, {400, 40}, {42, 48, 0}});
    }
    SECTION("Lanes seven and eight end one remap row and start the next") {
        check_lane(code, 7, {{32, 55}, {259, 287}, {560, 56}, {46, 48, 0}});
        check_lane(code, 8, {{32, 56}, {296, 328}, {640, 80}, {32, 49, 1}});
    }
    SECTION("Lanes fifteen and sixteen advance the accumulator M group and reset its N row") {
        check_lane(code, 15, {{32, 63}, {555, 615}, {1200, 136}, {46, 49, 1}});
        check_lane(code, 16, {{36, 48}, {0, 0}, {16, 160}, {32, 50, 2}});
    }
    SECTION("Lane sixty-three reaches the last accumulator and remap groups") {
        check_lane(code, 63, {{44, 63}, {555, 615}, {1248, 616}, {46, 55, 7}});
    }
}

TEST_CASE("K1 setup loads final epilogue fields from the selected argument record", "[isolated-unit][k1-output-setup]") {
    struct load_case { bool ordinary, external; u32 packed_split; };
    const auto test = GENERATE(load_case{true, false, 0x8001}, load_case{true, true, 1},
        load_case{false, false, 1}, load_case{false, true, 1}, load_case{true, true, 0x8002});
    CAPTURE(test.ordinary, test.external, test.packed_split);

    const auto assembly = app::emit_k1_output_inputs(test.ordinary);
    const program code{assembly};
    const auto start = test.ordinary ? "label_Summation_End_7" : "label_Summation_End_OptNLL";
    REQUIRE(code.labels.at(start) == 0);

    std::vector<std::string_view> retired;
    for (const auto& section : assembly.sections)
        if (const auto* alias = std::get_if<codegen::reference_alias_undef>(&section)) retired.push_back(alias->name);
    if (test.ordinary) {
        CHECK(retired == std::vector<std::string_view>{"sgprLoopCounterL", "sgprOrigLoopCounter", "sgprSrdA", "sgprSrdB"});
    } else {
        CHECK(retired.empty());
    }

    instruction_machine machine;
    constexpr u64 kernarg = 0x1234567890;
    machine.pair(tensilelite::test::typed_assembly::sgpr(0, 2), kernarg);
    machine.scalars[5] = 0xab00 | (test.external ? 2u : 0u);
    machine.scalars[46] = test.packed_split;
    machine.scalars[9] = 2; // FP32 stores.
    machine.vectors[27] = 1;

    // K1 launch ABI: pointer pairs, bias type and stride, activation
    // parameters and type. The external ABI has separate reserved fields.
    const std::vector<entry> inline_reads{
        {event::arguments, kernarg + 88, 32}, {event::arguments, kernarg + 120, 4},
    };
    const std::vector<entry> external_reads{
        {event::arguments, kernarg + 144, 16}, {event::arguments, kernarg + 160, 8},
        {event::arguments, kernarg + 184, 8}, {event::arguments, kernarg + 192, 4},
    };
    constexpr std::array<u32, 9> fields{9, 17, 33, 65, 2, 128, 513, 1025, 1};
    const auto& reads = test.external ? external_reads : inline_reads;
    std::size_t field = 0;
    for (const auto& [kind, address, width] : reads) {
        if (kind != event::arguments) continue;
        for (unsigned offset = 0; offset < width; offset += 4)
            machine.memory.emplace(address + offset, fields.at(field++));
    }

    machine.run(code);
    if (test.packed_split == 0x8002) {
        CHECK(machine.events.empty());
        CHECK(machine.scalars[48] == 0);
        CHECK(machine.scalars[56] == 0);
    } else {
        CHECK(machine.events == reads);
        std::array<u32, fields.size()> actual;
        std::copy_n(machine.scalars.begin() + 48, fields.size(), actual.begin());
        CHECK(actual == fields);
    }
    // Ordinary output sets the coordinate VGPRs only after its shift.
    CHECK(machine.vectors[1] == (test.ordinary ? 0 : 1));
}

namespace {
using tensilelite::test::typed_assembly::sgpr;
using tensilelite::test::typed_assembly::vgpr;
constexpr codegen::register_name c_descriptor{"sgprSrdC", sgpr(20, 4)};
constexpr codegen::register_name d_descriptor{"sgprSrdD", sgpr(16, 4)};
constexpr codegen::register_name split_count{"sgprGSU", sgpr(46)};
constexpr codegen::accumulator_range accumulators{0, 4};
} // namespace

TEST_CASE("K1 output setup stages FP32 bias and scale in distinct arrays after the reduction LDS",
          "[isolated-unit][k1-output-setup]") {
    const auto optimized = GENERATE(false, true);
    const codegen::output_setup setup{{}, accumulators, app::k1_setup_detail::k1_lanes,
        {c_descriptor, d_descriptor}, app::k1_setup_detail::k1_epilogue};
    const auto staging = app::emit_k1_staging(setup, optimized);
    CHECK(staging.lds.base == 1280);
    CHECK(staging.lds.bias == 0);
    CHECK(staging.lds.scale == 256); // One wave of 64 FP32 elements occupies this array.

    const tensilelite::test::typed_assembly::program code{staging.instructions};
    const auto suffix = optimized ? "" : "_1";
    const auto f32_bias = code.label(std::string("label_Load_Biasf32_0") + suffix);
    const auto f16_bias = code.label(std::string("label_Load_Biasf16_0") + suffix);
    const auto fp32_load = code.next("buffer_load_dword", f32_bias);
    const auto fp16_load = code.next("buffer_load_short_d16", f16_bias);
    CHECK(fp32_load < f16_bias);
    CHECK(fp16_load < code.label(std::string("label_Load_Bias_End") + suffix));
    CHECK(code.ops.at(fp32_load).memory().offen);
    CHECK(code.ops.at(fp16_load).memory().offen);
}

TEST_CASE("K1 output keeps shifted ordinary stores and the optimized epilogue on separate paths",
          "[integration][composition][k1-output-setup]") {
    const auto output = app::emit_k1_output_regions(c_descriptor, d_descriptor, split_count, accumulators);
    const tensilelite::test::typed_assembly::program ordinary{output.ordinary};
    const tensilelite::test::typed_assembly::program optimized{output.optimized};
    const auto shift_end = ordinary.label("label_ShiftVectorComponents1_GLVW0");
    const auto split_join = ordinary.label("label_GSU_5");
    const auto beta_zero = ordinary.label("label_GW_B0_GSU1");
    const auto beta_active = ordinary.label("label_GW_B1_GSU1");
    CHECK(ordinary.label("label_Summation_End_7") == 0);
    CHECK(ordinary.next("ds_bpermute_b32") < shift_end);
    CHECK(shift_end < ordinary.label("label_GW_B0_MB"));
    CHECK(ordinary.label("label_GW_B0_MB") < split_join);
    CHECK(split_join < ordinary.label("label_Load_Biasf32_0_1"));
    CHECK(ordinary.label("label_Load_Bias_End_1") < beta_zero);
    CHECK(beta_zero < beta_active);
    CHECK(ordinary.label("label_GW_End_2") == ordinary.ops.size());

    CHECK(optimized.label("label_Summation_End_OptNLL") == 0);
    CHECK(optimized.label("label_Load_Bias_End") == optimized.label("label_GW_B0_OptNLL_MB"));
    CHECK_FALSE(optimized.labels.contains("label_ShiftVectorComponents1_GLVW0"));
    CHECK_FALSE(optimized.labels.contains("label_GW_B0_MB"));
    CHECK(optimized.ops.back().opcode() == "s_endpgm");
}

TEST_CASE("K1 output rejects descriptors that disagree with the epilogue aliases",
          "[integration][k1-output-setup]") {
    using Catch::Matchers::Message;
    struct descriptors { codegen::register_name c, d, gsu; };
    const auto test = GENERATE(
        descriptors{{"wrongC", sgpr(20, 4)}, d_descriptor, split_count},
        descriptors{{"sgprSrdC", vgpr(20, 4)}, d_descriptor, split_count},
        descriptors{{"sgprSrdC", sgpr(24, 4)}, d_descriptor, split_count},
        descriptors{{"sgprSrdC", sgpr(20, 2)}, d_descriptor, split_count},
        descriptors{c_descriptor, {"wrongD", sgpr(16, 4)}, split_count},
        descriptors{c_descriptor, d_descriptor, {"wrongGSU", sgpr(46)}});
    REQUIRE_THROWS_MATCHES(app::emit_k1_output_regions(test.c, test.d, test.gsu, accumulators),
        std::invalid_argument, Message("K1 output descriptor bindings"));
}
