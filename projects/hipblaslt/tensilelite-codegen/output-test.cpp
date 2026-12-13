// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "output.hpp"
#include "entry.hpp"
#include <catch2/catch_test_macros.hpp>
TEST_CASE("Output emission validates register roles and reports its declared effects") {
    using tensilelite::codegen::launch_argument;
    using tensilelite::codegen::output_inputs;
    using tensilelite::codegen::output_registers;
    using tensilelite::codegen::argument_type;
    using tensilelite::codegen::declarations;
    using tensilelite::codegen::output_effects;
    using tensilelite::codegen::output_tile;
    using tensilelite::codegen::make_packed_launch_argument_layout;
    using tensilelite::codegen::resources;
    using tensilelite::codegen::s;
    using tensilelite::codegen::v;
    using tensilelite::codegen::validate_output;
    const output_inputs inputs{v(0),v(1),s(3),s(20),s(21),s(34,2),s(32,2),s(37),s(36),
                              s(30),s(31),s(38,2),s(40,2),s(42),s(43),s(4),s(46),s(44),s(45),s(69)};
    const output_registers output{v(6),v(5),v(7),v(8,2),v(10,2),v(24),v(25),v(26),v(27),v(28),s(70,2),s(72,2),s(74),0};
    REQUIRE_NOTHROW(validate_output(inputs,output));
    auto bad=output; bad.exec_inner=s(44,2);
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.address_scratch=v(0,2);
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.old_c=v(24);
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.column=v(6,2);
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    const auto program=output_tile(inputs,output,"output");
    const auto usage=resources(program,0,4);
    REQUIRE(usage.vector==29);
    REQUIRE(usage.scalar==75);
    REQUIRE(usage.accumulator_offset==32);
    REQUIRE(usage.accumulator_count==4);
    const auto effects=output_effects(output);
    REQUIRE(effects.writes_vcc);
    REQUIRE(effects.writes_scc);
    REQUIRE(effects.writes_exec);
    REQUIRE(effects.reads_global);
    REQUIRE(effects.writes_global);
    constexpr std::array<launch_argument,2> small_arguments{{{"x",argument_type::u32},{"p",argument_type::f32_pointer}}};
    constexpr auto packed = make_packed_launch_argument_layout(small_arguments);
    static_assert(packed.find("x").offset == 0 && packed.find("p").offset == 4);
    static_assert(packed.payload_bytes == 12 && packed.segment_bytes == 16);
    auto small_layout = packed;
    small_layout.segment_alignment=16;
    std::ostringstream metadata;
    declarations(metadata,"layout_test",program,small_layout,usage);
    REQUIRE(metadata.str().find(".kernarg_segment_align: 16")!=std::string::npos);
    REQUIRE(metadata.str().find(".kernarg_segment_size: 16")!=std::string::npos);
}

TEST_CASE("Strided batch bases reject overlapping scalar registers") {
    using tensilelite::codegen::batch_tensor;
    using tensilelite::codegen::s;
    using tensilelite::codegen::strided_batch_bases;
    const std::array valid_batch{batch_tensor{s(24,2),s(48),2},batch_tensor{s(32,2),s(50),4}};
    REQUIRE_NOTHROW((void)strided_batch_bases(valid_batch,s(4),s(64,2)));
    const std::array invalid_batch{batch_tensor{s(24,2),s(25),2}};
    REQUIRE_THROWS_AS((void)strided_batch_bases(invalid_batch,s(4),s(64,2)), std::invalid_argument);
}
