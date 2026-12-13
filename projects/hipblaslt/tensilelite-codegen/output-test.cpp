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
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::make_vector_register_operand;
    using tensilelite::codegen::validate_output;
    const output_inputs inputs{make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{1}),make_scalar_register_operand(register_index{3}),make_scalar_register_operand(register_index{20}),make_scalar_register_operand(register_index{21}),make_scalar_register_operand(register_index{34},register_count{2}),make_scalar_register_operand(register_index{32},register_count{2}),make_scalar_register_operand(register_index{37}),make_scalar_register_operand(register_index{36}),
                              make_scalar_register_operand(register_index{30}),make_scalar_register_operand(register_index{31}),make_scalar_register_operand(register_index{38},register_count{2}),make_scalar_register_operand(register_index{40},register_count{2}),make_scalar_register_operand(register_index{42}),make_scalar_register_operand(register_index{43}),make_scalar_register_operand(register_index{4}),make_scalar_register_operand(register_index{46}),make_scalar_register_operand(register_index{44}),make_scalar_register_operand(register_index{45}),make_scalar_register_operand(register_index{69})};
    const output_registers output{make_vector_register_operand(register_index{6}),make_vector_register_operand(register_index{5}),make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{8},register_count{2}),make_vector_register_operand(register_index{10},register_count{2}),make_vector_register_operand(register_index{24}),make_vector_register_operand(register_index{25}),make_vector_register_operand(register_index{26}),make_vector_register_operand(register_index{27}),make_vector_register_operand(register_index{28}),make_scalar_register_operand(register_index{70},register_count{2}),make_scalar_register_operand(register_index{72},register_count{2}),make_scalar_register_operand(register_index{74}),0};
    REQUIRE_NOTHROW(validate_output(inputs,output));
    auto bad=output; bad.exec_inner=make_scalar_register_operand(register_index{44},register_count{2});
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.address_scratch=make_vector_register_operand(register_index{0},register_count{2});
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.old_c=make_vector_register_operand(register_index{24});
    REQUIRE_THROWS_AS(validate_output(inputs,bad), std::invalid_argument);
    bad=output; bad.column=make_vector_register_operand(register_index{6},register_count{2});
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
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::strided_batch_bases;
    const std::array valid_batch{batch_tensor{make_scalar_register_operand(register_index{24},register_count{2}),make_scalar_register_operand(register_index{48}),2},batch_tensor{make_scalar_register_operand(register_index{32},register_count{2}),make_scalar_register_operand(register_index{50}),4}};
    REQUIRE_NOTHROW((void)strided_batch_bases(valid_batch,make_scalar_register_operand(register_index{4}),make_scalar_register_operand(register_index{64},register_count{2})));
    const std::array invalid_batch{batch_tensor{make_scalar_register_operand(register_index{24},register_count{2}),make_scalar_register_operand(register_index{25}),2}};
    REQUIRE_THROWS_AS((void)strided_batch_bases(invalid_batch,make_scalar_register_operand(register_index{4}),make_scalar_register_operand(register_index{64},register_count{2})), std::invalid_argument);
}
