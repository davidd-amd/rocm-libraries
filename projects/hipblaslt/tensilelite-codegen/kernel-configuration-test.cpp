// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"
#include "app/k1-descriptor.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
namespace k=tensilelite::kernel;

void check_tile_origin(const c::kernel_configuration& config, unsigned expected) {
    c::batch_detail::writer writer;
    c::batch_detail::tile_offset(writer, c::make_scalar_register_operand(c::register_index{18}, c::register_count{2}), {"Wg", c::make_scalar_register_operand(c::register_index{2})}, config.tile[0], nullptr);
    tensilelite::test::instruction_machine m;
    m.write(c::make_scalar_register_operand(c::register_index{2}), 3);
    m.execute(writer.assembly);
    REQUIRE(m.read(c::make_scalar_register_operand(c::register_index{18}, c::register_count{2}))==expected);
}

void check_mfma(const c::kernel_configuration& config, unsigned first, unsigned second) {
    c::reduction_detail::writer writer;
    const c::reduction_operand_pairs data{{"vgprA", c::make_vector_register_operand(c::register_index{6}, c::register_count{2})}, {"vgprB", c::make_vector_register_operand(c::register_index{10}, c::register_count{2})}, {"unused", c::make_vector_register_operand(c::register_index{14}, c::register_count{2})}};
    c::reduction_detail::mfma(writer, data, {0, 4}, 2, config.mfma, config.operand_order);
    const auto& instruction=std::get<c::assembly_instruction>(
        std::get<c::reference_instructions>(writer.assembly.sections.at(0)).sequence.nodes().at(0));
    REQUIRE(instruction.opcode=="v_mfma_f32_16x16x16_f16");
    REQUIRE(std::get<c::register_operand>(instruction.operands.at(1)).first==first);
    REQUIRE(std::get<c::register_operand>(instruction.operands.at(2)).first==second);
}

void check_external_selection(const c::kernel_configuration& config, unsigned second_record, unsigned global) {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto& layout=app::external_layout(config.arguments);
    const auto selection=c::emit_grouped_selection(entry.bindings, {124, layout.record_bytes}, regs.selection,
        app::k0_grouped_labels, config.tile);
    const auto external=c::emit_external_arguments(selection, selection.table_base, layout, app::k0_external_registers(regs.packed.fields));
    tensilelite::test::instruction_machine m;
    m.memory.resize(512/4);
    // Problem 0 (M=17, N=1) has one K0 workgroup and two K1 workgroups.
    m.memory[0]=17; m.memory[1]=1; m.memory[2]=1; m.memory[3]=32;
    m.memory[second_record/4]=17; m.memory[second_record/4+1]=1;
    m.memory[second_record/4+2]=1; m.memory[second_record/4+3]=32;
    m.memory[(second_record+32)/4]=0x120000;
    m.write(entry.bindings.gemm_count, 2);
    m.write(entry.bindings.argument_base.range, m.base);
    m.write(entry.bindings.arg_type.range, 2);
    m.write(entry.bindings.gsu.range, 1);
    m.write(entry.bindings.workgroups.range.part(0), global);
    REQUIRE(m.execute(selection.instructions)==selection.labels.load_external);
    REQUIRE(m.read(selection.problem_index)==1);
    REQUIRE(m.read(selection.local_workgroup)==0);
    REQUIRE(m.execute(external.instructions).empty());
    m.wait();
    REQUIRE(m.read(external.grouped->record_base.range)==m.base+second_record);
    REQUIRE(m.read(external.fields.a)==0x120000);
    REQUIRE((m.loads.at(1)==std::pair{second_record, 16u}));
    REQUIRE((m.loads.at(4)==std::pair{second_record+32, 8u}));
}

} // namespace

TEST_CASE("K0 and K1 configurations drive launch, routing, and MFMA", "[integration]") {
    const auto& k0=k::describe(k::k0_request);
    const auto& k1=k::describe(k::k1_request);
    REQUIRE(k0.workgroup.threads()==256);
    REQUIRE(k1.workgroup.threads()==64);
    REQUIRE(k0.wavefront==64);
    REQUIRE(k1.wavefront==64);
    check_tile_origin(k0, 96);
    check_tile_origin(k1, 48);
    check_mfma(k0, 10, 6);
    check_mfma(k1, 6, 10);
    check_external_selection(k0, 228, 1);
    check_external_selection(k1, 196, 2);
    const auto original=k::launch_arguments(k0.arguments), grouped=k::launch_arguments(k1.arguments);
    REQUIRE(original.slots.size()==33);
    REQUIRE(original.segment_bytes==176);
    REQUIRE(grouped.slots.size()==29);
    REQUIRE(grouped.segment_bytes==144);
    REQUIRE(grouped.slots[8].offset==32);
    REQUIRE(grouped.slots.back().offset==136);
    for (const auto& s:grouped.slots) REQUIRE(!s.argument.name.starts_with("batchOffset"));
    const auto descriptor=app::k1_reference_descriptor;
    REQUIRE(descriptor.max_workgroup_size==64);
    REQUIRE(descriptor.wavefront==64);
    REQUIRE(descriptor.group_segment_bytes==6528);
    REQUIRE(descriptor.registers.scalar==70);
    REQUIRE(descriptor.registers.vector==44);
}

TEST_CASE("Kernel configuration validation rejects the first invalid field", "[isolated-unit][configuration]") {
    auto config=app::grouped_gfx950;
    std::string_view expected;
    SECTION("Workgroups from one wave through four waves are supported") {
        config=GENERATE(app::grouped_gfx950, app::ordinary_gfx950);
    }
    SECTION("The instruction schedule requires wave64") {
        config.wavefront=GENERATE(0u, 32u, 128u);
        expected="wavefront";
    }
    SECTION("Dimensions must be nonzero and the workgroup must fit complete waves") {
        config.workgroup=GENERATE(c::workgroup_shape{0, 4, 1}, c::workgroup_shape{16, 0, 1},
            c::workgroup_shape{16, 4, 0}, c::workgroup_shape{257, 1, 1}, c::workgroup_shape{1, 257, 1},
            c::workgroup_shape{1, 1, 257}, c::workgroup_shape{64, 5, 1}, c::workgroup_shape{16, 3, 1});
        expected="workgroup";
    }
    SECTION("The emitter only implements the reference MFMA shape") {
        config.mfma.k=32;
        expected="MFMA shape";
    }
    SECTION("A wave group must cover the power of two tile on each axis") {
        const auto axis=GENERATE(0u, 1u);
        const auto [tile, waves]=GENERATE(table<unsigned, unsigned>({{0, 1}, {17, 1}, {16, 0}, {32, 1}}));
        CAPTURE(axis, tile, waves);
        config.tile[axis]=tile;
        config.wave_group[axis]=waves;
        expected="macro tile or matrix wave group";
    }
    SECTION("The workgroup must launch one wave for each tile in the wave group") {
        config.workgroup.x=32;
        expected="matrix wave group";
    }
    SECTION("Reduction depth must contain a nonzero whole number of MFMA steps") {
        config.depth_u=GENERATE(0u, 15u, 17u);
        expected="DepthU";
    }
    SECTION("The launch ABI must name a known argument layout") {
        config.arguments=static_cast<c::launch_abi>(4);
        expected="argument layout";
    }
    CHECK(c::validate_configuration(config)==expected);
}

TEST_CASE("MFMA opcode selection never substitutes an unsupported shape", "[isolated-unit][configuration]") {
    SECTION("The captured FP16 inputs accumulate into a 16x16 FP32 tile") {
        CHECK(c::mfma_opcode({16, 16, 16, 1})=="v_mfma_f32_16x16x16_f16");
    }
    SECTION("Different dimensions or block count have no opcode in this generator") {
        const auto shape=GENERATE(c::mfma_shape{32, 16, 16, 1}, c::mfma_shape{16, 32, 16, 1},
            c::mfma_shape{16, 16, 32, 1}, c::mfma_shape{16, 16, 16, 2});
        REQUIRE_THROWS_MATCHES(c::mfma_opcode(shape), std::invalid_argument,
            Catch::Matchers::Message("unsupported MFMA shape"));
    }
}
