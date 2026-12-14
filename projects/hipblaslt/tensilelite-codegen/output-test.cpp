// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "output.hpp"
#include "entry.hpp"
#include "ordinary-output.hpp"
#include "output-lane-test-model.hpp"
#include "output-variant-input-fixture.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace c = tensilelite::codegen;
namespace machine = tensilelite::test::ordinary_output;
using Catch::Matchers::Message;
using namespace tensilelite::test::output_variant;

constexpr c::output_inputs tile_inputs{
    .serial=vgpr(0), .row=vgpr(1), .workgroup_y=sgpr(3), .m=sgpr(20), .n=sgpr(21),
    .address_c=sgpr(34, 2), .address_d=sgpr(32, 2), .stride_c_n=sgpr(37), .stride_d_n=sgpr(36),
    .alpha=sgpr(30), .beta=sgpr(31), .scale=sgpr(38, 2), .bias=sgpr(40, 2), .bias_type=sgpr(42),
    .bias_stride=sgpr(43), .batch=sgpr(4), .activation_type=sgpr(46), .activation_alpha=sgpr(44),
    .activation_beta=sgpr(45), .one=sgpr(69)};
constexpr c::output_registers tile_registers{
    .column=vgpr(6), .column_base=vgpr(5), .index=vgpr(7), .address=vgpr(8, 2), .address_scratch=vgpr(10, 2),
    .value=vgpr(24), .temporary=vgpr(25), .old_c=vgpr(26), .bias_value=vgpr(27), .scale_value=vgpr(28),
    .exec_outer=sgpr(70, 2), .exec_inner=sgpr(72, 2), .scalar_scratch=sgpr(74), .accumulator_first=0};
}

TEST_CASE("Output emission validates register roles and reports its declared effects", "[isolated-unit]") {
    auto output=tile_registers;
    SECTION("The declared scratch and condition flags can be written without clobbering a live input") {
        REQUIRE_NOTHROW(c::validate_output(tile_inputs, output));
        const auto effects=c::output_effects(output);
        CHECK(effects.writes_vcc);
        CHECK(effects.writes_scc);
        CHECK(effects.writes_exec);
        CHECK(effects.reads_global);
        CHECK(effects.writes_global);
        REQUIRE(effects.register_writes.size()==13);
        CHECK(effects.register_writes.back().first==tile_registers.scalar_scratch.first);
    }
    SECTION("An EXEC save pair cannot clobber the activation controls") {
        output.exec_inner=sgpr(44, 2);
        REQUIRE_THROWS_WITH(c::validate_output(tile_inputs, output), "output clobber overlaps input");
    }
    SECTION("A temporary address cannot overwrite the serial and row") {
        output.address_scratch=vgpr(0, 2);
        REQUIRE_THROWS_WITH(c::validate_output(tile_inputs, output), "output clobber overlaps input");
    }
    SECTION("The old C value and output value need separate registers") {
        output.old_c=output.value;
        REQUIRE_THROWS_WITH(c::validate_output(tile_inputs, output), "output clobber roles overlap");
    }
    SECTION("The column must fit in exactly one register") {
        output.column=vgpr(6, 2);
        REQUIRE_THROWS_WITH(c::validate_output(tile_inputs, output), "output vector role shape");
    }
}

TEST_CASE("Output tile assembly starts with lane coordinates and writes all four accumulators", "[isolated-unit][output]") {
    const auto sequence=c::output_tile(tile_inputs, tile_registers, "tile");
    std::ostringstream out;
    out << sequence;
    const auto text=out.str();
    CHECK(text.starts_with("  v_and_b32 v5, 63, v0\n  v_lshrrev_b32 v5, 4, v5\n"
                           "  v_lshlrev_b32 v5, 2, v5\n  v_lshrrev_b32 v7, 7, v0\n"
                           "  v_lshlrev_b32 v7, 4, v7\n  v_add_u32 v5, v7, v5\n"
                           "  s_lshl_b32 s74, s3, 5\n  v_add_u32 v5, s74, v5\n"));
    const auto accumulator=GENERATE(0u, 1u, 2u, 3u);
    const auto read="  v_accvgpr_read_b32 v24, acc"+std::to_string(accumulator)+"\n";
    const auto position=text.find(read);
    REQUIRE(position!=std::string::npos);
    CHECK(text.find(read, position+1)==std::string::npos);
    CHECK(text.ends_with("tile_3_restore:\n  s_mov_b64 exec, s[72:73]\n  s_mov_b64 exec, s[70:71]\n"));
}

TEST_CASE("Output tile assembly and descriptor agree on resource and argument metadata", "[integration][output]") {
    const auto program=c::output_tile(tile_inputs, tile_registers, "output");
    const auto usage=c::resources(program, 0, 4);
    CHECK(usage.vector==29);
    CHECK(usage.scalar==75);
    CHECK(usage.accumulator_offset==32);
    CHECK(usage.accumulator_count==4);
    constexpr std::array<c::launch_argument, 2> small_arguments{{
        {"x", c::argument_type::u32}, {"p", c::argument_type::f32_pointer}}};
    constexpr auto packed = c::make_packed_launch_argument_layout(small_arguments);
    static_assert(packed.find("x").offset == 0 && packed.find("p").offset == 4);
    static_assert(packed.payload_bytes == 12 && packed.segment_bytes == 16);
    auto small_layout = packed;
    small_layout.segment_alignment=16;
    std::ostringstream metadata;
    c::declarations(metadata, "layout_test", program, small_layout, usage);
    REQUIRE(metadata.str().find(".kernarg_segment_align: 16")!=std::string::npos);
    REQUIRE(metadata.str().find(".kernarg_segment_size: 16")!=std::string::npos);
}

TEST_CASE("Strided batch bases reject overlapping scalar registers", "[isolated-unit]") {
    using tensilelite::codegen::batch_tensor;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::strided_batch_bases;
    const std::array valid_batch{batch_tensor{make_scalar_register_operand(register_index{24}, register_count{2}), make_scalar_register_operand(register_index{48}), 2}, batch_tensor{make_scalar_register_operand(register_index{32}, register_count{2}), make_scalar_register_operand(register_index{50}), 4}};
    REQUIRE_NOTHROW((void)strided_batch_bases(valid_batch, make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{64}, register_count{2})));
    const std::array invalid_batch{batch_tensor{make_scalar_register_operand(register_index{24}, register_count{2}), make_scalar_register_operand(register_index{25}), 2}};
    REQUIRE_THROWS_AS((void)strided_batch_bases(invalid_batch, make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{64}, register_count{2})), std::invalid_argument);
}

TEST_CASE("Beta-active writes alpha times scaled accumulator plus bias and beta times C", "[isolated-unit][output-variant]") {
    const auto code = c::emit_beta_active_output(variant_inputs, variant_registers, beta_reads, active_labels);

    SECTION("Full tiles advance C and D by their own strides and write all four rows") {
        const auto result = machine::run_lane(code, variant_inputs,
            {.beta_bits=std::bit_cast<std::uint32_t>(0.5f), .scale=2, .bias=-7, .c=6},
            active_labels.output_end);
        CHECK(result.exit == active_labels.output_end);
        CHECK(result.read_c == std::vector<std::uint64_t>{0x100000, 0x100100, 0x100200, 0x100300});
        CHECK(result.stores == std::vector<std::pair<std::uint64_t, float>>{
            {0x200000, -1.0f}, {0x200140, -1.0f}, {0x200280, -1.0f}, {0x2003c0, -1.0f}});
    }
    SECTION("The last tile reads and writes only active columns") {
        const auto result = machine::run_lane(code, variant_inputs,
            {.beta_bits=std::bit_cast<std::uint32_t>(0.5f), .edge=true, .scale=2, .bias=-7, .c=6},
            active_labels.output_end);
        CHECK(result.exit == active_labels.output_end);
        CHECK(result.read_c == std::vector<std::uint64_t>{0x100080, 0x100180});
        CHECK(result.stores == std::vector<std::pair<std::uint64_t, float>>{{0x200080, -1.0f}, {0x2001c0, -1.0f}});
    }
    SECTION("The first invalid M coordinate suppresses all C reads and D writes") {
        const auto result = machine::run_lane(code, variant_inputs,
            {.beta_bits=std::bit_cast<std::uint32_t>(0.5f), .edge=true,
             .grid=machine::lane_grid{{32, 34}, {2, 2}, {1, 1}}},
            active_labels.output_end);
        CHECK(result.exit == active_labels.output_end);
        CHECK(result.read_c.empty());
        CHECK(result.stores.empty());
    }
}

TEST_CASE("Beta-active applies each activation after adding the scaled old C", "[isolated-unit][output-variant]") {
    const auto [activation, expected] = GENERATE(Catch::Generators::table<unsigned, float>({
        {0, -1.0f},       // Identity.
        {3, -0.158808f},  // GELU.
        {5, 0.0f},        // ReLU.
        {6, 0.2689414f},  // Sigmoid.
        {11, -0.2689414f}, // SiLU.
        {13, -0.5f},      // Clipped ReLU.
    }));
    const bool edge=GENERATE(false, true);
    CAPTURE(activation, edge);
    const auto code=c::emit_beta_active_output(variant_inputs, variant_registers, beta_reads, active_labels);
    const auto result=machine::run_lane(code, variant_inputs,
        {.beta_bits=std::bit_cast<std::uint32_t>(0.5f), .activation=activation, .edge=edge,
         .scale=2, .bias=-7, .c=6},
        active_labels.output_end);
    CHECK(result.exit==active_labels.output_end);
    REQUIRE(result.stores.size()==(edge ? 2u : 4u));
    CHECK(std::ranges::all_of(result.stores, [&](const auto& store) {
        return std::abs(store.second-expected)<2e-6f;
    }));
}

TEST_CASE("Output variants reject invalid dispatch labels and operand placement", "[isolated-unit][output-variant]") {
    auto inputs = variant_inputs;
    auto registers = variant_registers;
    auto labels = zero_labels;
    auto beta_active_entry = active_labels.entry;
    const char* diagnostic = nullptr;

    SECTION("The beta-active entry must not shadow a beta-zero label") {
        beta_active_entry = labels.edge_m;
        diagnostic = "output variant labels must be unique";
    }
    SECTION("Activation labels for the two edge paths may not collide") {
        labels.edge_activation_suffix = labels.normal_activation_suffix;
        diagnostic = "output variant labels must be unique";
    }
    SECTION("Alpha and beta share an aligned SGPR pair") {
        inputs.beta.range = sgpr(21);
        diagnostic = "K0 output requires adjacent alpha and beta";
    }
    SECTION("Four accumulators must start at a group boundary") {
        inputs.accumulators.first = 5;
        diagnostic = "K0 output accumulator range";
    }
    SECTION("A reference alias must contain both copied accumulator words") {
        registers.value_alias.range = vgpr(8);
        diagnostic = "output value range does not match its reference alias";
    }
    SECTION("Remainders obtained with a bit mask require power of two tile sizes") {
        inputs.tile[1] = GENERATE(0u, 48u);
        diagnostic = "output edge checks require power-of-two tiles";
    }
    SECTION("LDS planes cannot overlap") {
        inputs.scale_lds = 124;
        diagnostic = "K0 output LDS placement or buffer OOB binding";
    }
    SECTION("Output clipping must use the reference OOB address") {
        inputs.buffer_oob.value = 0xffffefff;
        diagnostic = "K0 output LDS placement or buffer OOB binding";
    }
    REQUIRE_THROWS_MATCHES((void)c::emit_beta_zero_output(inputs, registers, labels, beta_active_entry),
        std::invalid_argument, Message(diagnostic));
}

TEST_CASE("Beta-active read scratch cannot overwrite operands still needed for stores", "[isolated-unit][output-variant]") {
    auto inputs = variant_inputs;
    auto reads = beta_reads;
    SECTION("C and D descriptors advance independently") {
        inputs.descriptors[1] = inputs.descriptors[0];
    }
    SECTION("C row reads cannot overwrite the lane coordinate") {
        reads.normal_offset = inputs.lanes.c_row;
    }
    SECTION("An edge C value cannot overwrite its D offset") {
        reads.edge_values[1] = variant_registers.edge.d_offsets[1];
    }
    REQUIRE_THROWS_MATCHES((void)c::emit_beta_active_output(inputs, variant_registers, reads, active_labels),
        std::invalid_argument, Message("grouped scalar roles overlap"));
}

TEST_CASE("Ordinary output label validation allows the common exit", "[isolated-unit][output-variant]") {
    REQUIRE_NOTHROW(c::validate_ordinary_output_labels({zero_labels, active_labels}));
}

TEST_CASE("Ordinary output requires one shared exit and unique route labels", "[isolated-unit][output-variant]") {
    c::ordinary_output_labels labels{zero_labels, active_labels};
    const char* diagnostic = nullptr;
    SECTION("Both variants must branch to the same final label") {
        labels.beta_active.output_end = "different_exit";
        diagnostic = "ordinary output routes require one shared exit";
    }
    SECTION("Edge routes cannot share a definition across variants") {
        labels.beta_active.edge_m = labels.beta_zero.edge_n;
        diagnostic = "output variant labels must be unique";
    }
    SECTION("Generated activation labels cannot share a definition across variants") {
        labels.beta_active.normal_activation_suffix = labels.beta_zero.edge_activation_suffix;
        diagnostic = "output variant labels must be unique";
    }

    REQUIRE_THROWS_MATCHES(c::validate_ordinary_output_labels(labels), std::invalid_argument, Message(diagnostic));
}

TEST_CASE("Both ordinary output variants receive the settled lane, descriptor, and staging bindings",
          "[isolated-unit][output-variant]") {
    c::output_setup setup{};
    setup.lanes={vgpr(30), vgpr(31), vgpr(32), vgpr(33)};
    setup.accumulators={124, 4};
    setup.store_descriptors={{{"staged_c", sgpr(44, 4)}, {"staged_d", sgpr(48, 4)}}};
    setup.epilogue.activation_type={"staged_act", sgpr(52)};
    setup.epilogue.activation_alpha={"staged_alpha", sgpr(53)};
    setup.epilogue.activation_beta={"staged_beta", sgpr(54)};
    const c::output_staging staging{{}, {128, 640}};
    auto inherited=variant_inputs;
    inherited.tile={32, 16};

    const auto result=c::bind_output_variants(setup, staging, inherited);
    CHECK(result.lanes.m.first==30);
    CHECK(result.lanes.n.first==31);
    CHECK(result.lanes.c_row.first==32);
    CHECK(result.lanes.d_row.first==33);
    CHECK(result.accumulators.first==124);
    CHECK(result.accumulators.width==4);
    CHECK(result.descriptors[0].name=="staged_c");
    CHECK(result.descriptors[0].range.first==44);
    CHECK(result.descriptors[1].name=="staged_d");
    CHECK(result.descriptors[1].range.first==48);
    CHECK(result.activation_type.range.first==52);
    CHECK(result.activation_alpha.range.first==53);
    CHECK(result.activation_beta.range.first==54);
    CHECK(result.bias_lds==128);
    CHECK(result.scale_lds==640);
    CHECK(result.tile==std::array{32u, 16u});
    CHECK(result.mapped_x.name=="map_x");
    CHECK(result.mapped_y.name=="map_y");
    CHECK(result.stride_c_n.range.first==14);
    CHECK(result.stride_d_n.range.first==15);
    CHECK(result.beta.range.first==17);
}

TEST_CASE("Reference activation describes a writable register and retains the SiLU decimal literal", "[isolated-unit][output-variant]") {
    c::reduction_detail::writer writer;
    constexpr c::register_name result{"value", vgpr(8)};
    constexpr c::register_name alpha{"alpha", sgpr(0)}, beta{"beta", sgpr(1)};
    SECTION("An immediate cannot receive activation results") {
        REQUIRE_THROWS_MATCHES(c::emit_reference_activation(writer, c::activation_kind::silu,
            c::reduction_detail::hex(0), vgpr(9), alpha, beta),
            std::invalid_argument, Message("activation result must be a register"));
    }
    SECTION("SiLU keeps reference spelling and emits the reciprocal and final result") {
        c::emit_reference_activation(writer, c::activation_kind::silu,
            c::reduction_detail::named(result), vgpr(9), alpha, beta);
        const auto asm_text=c::render_reference_assembly(writer.assembly);
        CHECK(asm_text.starts_with("v_mul_f32 v9, -1.4426950408889634, v[value]"));
        CHECK(asm_text.find("v_rcp_f32 v9, v9")!=std::string::npos);
        CHECK(asm_text.find("v_mul_f32 v[value], v[value], v9")!=std::string::npos);
    }
}
