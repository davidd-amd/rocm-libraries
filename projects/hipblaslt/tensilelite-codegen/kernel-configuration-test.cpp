// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"
#include "app/k1-descriptor.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
namespace k=tensilelite::kernel;

void check_tile_origin(const c::kernel_configuration& config,unsigned expected) {
    c::batch_detail::writer writer;
    c::batch_detail::tile_offset(writer,c::make_scalar_register_operand(c::register_index{18},c::register_count{2}),{"Wg",c::make_scalar_register_operand(c::register_index{2})},config.tile[0],nullptr);
    tensilelite::test::instruction_machine m;
    m.write(c::make_scalar_register_operand(c::register_index{2}),3);
    m.execute(writer.assembly);
    REQUIRE(m.read(c::make_scalar_register_operand(c::register_index{18},c::register_count{2}))==expected);
}

void check_mfma(const c::kernel_configuration& config,unsigned first,unsigned second) {
    c::reduction_detail::writer writer;
    const c::reduction_operand_pairs data{{"vgprA",c::make_vector_register_operand(c::register_index{6},c::register_count{2})},{"vgprB",c::make_vector_register_operand(c::register_index{10},c::register_count{2})},{"unused",c::make_vector_register_operand(c::register_index{14},c::register_count{2})}};
    c::reduction_detail::mfma(writer,data,{0,4},2,config.mfma,config.operand_order);
    const auto& instruction=std::get<c::assembly_instruction>(
        std::get<c::reference_instructions>(writer.assembly.sections.at(0)).sequence.nodes().at(0));
    REQUIRE(instruction.opcode=="v_mfma_f32_16x16x16_f16");
    REQUIRE(std::get<c::register_operand>(instruction.operands.at(1)).first==first);
    REQUIRE(std::get<c::register_operand>(instruction.operands.at(2)).first==second);
}

void check_external_selection(const c::kernel_configuration& config,unsigned second_record,unsigned global) {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto& layout=app::external_layout(config.arguments);
    const auto selection=c::emit_grouped_selection(entry.bindings,{124,layout.record_bytes},regs.selection,
        app::k0_grouped_labels,config.tile);
    const auto external=c::emit_external_arguments(selection,selection.table_base,layout,app::k0_external_registers(regs.packed.fields));
    tensilelite::test::instruction_machine m;
    m.memory.resize(512/4);
    // Problem 0 (M=17, N=1) has one K0 workgroup and two K1 workgroups.
    m.memory[0]=17; m.memory[1]=1; m.memory[2]=1; m.memory[3]=32;
    m.memory[second_record/4]=17; m.memory[second_record/4+1]=1;
    m.memory[second_record/4+2]=1; m.memory[second_record/4+3]=32;
    m.memory[(second_record+32)/4]=0x120000;
    m.write(entry.bindings.gemm_count,2);
    m.write(entry.bindings.argument_base.range,m.base);
    m.write(entry.bindings.arg_type.range,2);
    m.write(entry.bindings.gsu.range,1);
    m.write(entry.bindings.workgroups.range.part(0),global);
    REQUIRE(m.execute(selection.instructions)==selection.labels.load_external);
    REQUIRE(m.read(selection.problem_index)==1);
    REQUIRE(m.read(selection.local_workgroup)==0);
    REQUIRE(m.execute(external.instructions).empty());
    m.wait();
    REQUIRE(m.read(external.grouped->record_base.range)==m.base+second_record);
    REQUIRE(m.read(external.fields.a)==0x120000);
    REQUIRE((m.loads.at(1)==std::pair{second_record,16u}));
    REQUIRE((m.loads.at(4)==std::pair{second_record+32,8u}));
}

c::output_staging k1_staging(bool optimized) {
    using c::make_scalar_register_operand;
    using c::register_index;
    using c::register_count;
    using c::make_vector_register_operand;
    const c::output_setup setup{{},{0,4},{make_vector_register_operand(register_index{0}),make_vector_register_operand(register_index{1}),make_vector_register_operand(register_index{2}),make_vector_register_operand(register_index{3})},
        {{{"sgprSrdC",make_scalar_register_operand(register_index{20},register_count{4})},{"sgprSrdD",make_scalar_register_operand(register_index{16},register_count{4})}}},
        {{"sgprAddressScaleAlphaVec",make_scalar_register_operand(register_index{48},register_count{2})},{"sgprAddressBias",make_scalar_register_operand(register_index{50},register_count{2})},{"sgprBiasType",make_scalar_register_operand(register_index{52})},{"sgprBiasStride",make_scalar_register_operand(register_index{53})},
         {"sgpractivationAlpha",make_scalar_register_operand(register_index{54})},{"sgpractivationBeta",make_scalar_register_operand(register_index{55})},{"sgprActivationType",make_scalar_register_operand(register_index{56})},
         {"sgprSrdScaleAlphaVec",make_scalar_register_operand(register_index{28},register_count{4})},{"sgprSrdBias",make_scalar_register_operand(register_index{32},register_count{4})}}};
    const auto& config=app::grouped_gfx950;
    const c::output_staging_inputs input{{"vgprSerial",make_vector_register_operand(register_index{27})},{"sgprWorkGroup0",make_scalar_register_operand(register_index{2})},{"sgprWorkGroup1",make_scalar_register_operand(register_index{3})},
        {"sgprWorkGroup2",make_scalar_register_operand(register_index{4})},{"sgprSizeI",make_scalar_register_operand(register_index{24})},{"Srd127_96",0x20000},
        optimized ? c::output_staging_labels{"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"}
                  : c::output_staging_labels{"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"},
        config.tile,{0,static_cast<unsigned>(config.workgroup.threads())*4,config.epilogue_lds_base},false};
    return c::emit_output_staging(setup,input,{make_vector_register_operand(register_index{14}),make_vector_register_operand(register_index{15}),make_vector_register_operand(register_index{16}),make_vector_register_operand(register_index{17}),make_vector_register_operand(register_index{9}),make_scalar_register_operand(register_index{8})},
        optimized ? c::output_staging_entry::optimized : c::output_staging_entry::after_workspace_join);
}

} // namespace

TEST_CASE("K0 and K1 configurations drive launch, routing, and MFMA") {
    const auto& k0=k::describe(k::k0_request);
    const auto& k1=k::describe(k::k1_request);
    REQUIRE(k0.workgroup.threads()==256);
    REQUIRE(k1.workgroup.threads()==64);
    REQUIRE(k0.wavefront==64);
    REQUIRE(k1.wavefront==64);
    check_tile_origin(k0,96);
    check_tile_origin(k1,48);
    check_mfma(k0,10,6);
    check_mfma(k1,6,10);
    check_external_selection(k0,228,1);
    check_external_selection(k1,196,2);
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

TEST_CASE("Unsupported kernel profiles and malformed configurations report their cause") {
    auto invalid=k::describe(k::k1_request);
    invalid.mfma.k=32;
    REQUIRE(c::validate_configuration(invalid)=="MFMA shape");
    invalid=k::describe(k::k1_request); invalid.workgroup.x=256;
    REQUIRE(c::validate_configuration(invalid)=="workgroup");
    invalid=k::describe(k::k1_request); invalid.tile[0]=32;
    REQUIRE(c::validate_configuration(invalid)=="macro tile or matrix wave group");
    invalid=k::describe(k::k1_request); invalid.arguments=static_cast<c::launch_abi>(4);
    REQUIRE(c::validate_configuration(invalid)=="argument layout");
    REQUIRE(std::holds_alternative<k::generation_error>(k::generate({"bogus","gfx950",64})));
    REQUIRE(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx1100",64})));
    REQUIRE(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx950",32})));
    REQUIRE(std::holds_alternative<k::generation_error>(k::generate_product_k0("0foo")));
}

TEST_CASE("Narrow K0 replay retains its launch ABI and checks the LDS allocation") {
    auto narrow=k::describe(k::k0_request);
    const auto original=k::launch_arguments(narrow.arguments);
    narrow.tile[1]=16;
    narrow.wave_group[1]=1;
    narrow.workgroup.x=16;
    narrow.lds_bytes=7424;
    const auto replay=k::detail::generate_ordinary(narrow,"test_ordinary_narrow",456);
    REQUIRE(replay.info.arguments.slots.data()==original.slots.data());
    REQUIRE(replay.info.lds_bytes==7424);
    REQUIRE(replay.info.resources.scalar==80);
    REQUIRE(replay.info.resources.vector==53);
    REQUIRE(replay.info.resources.accumulator_offset==56);
    REQUIRE(replay.primary.source.find(".amdhsa_user_sgpr_kernarg_preload_length 11")!=std::string::npos);
    REQUIRE(replay.worker);
    REQUIRE(replay.worker->math_clocks_unrolled_loop==456);
    REQUIRE(replay.worker->threads==128);
    narrow.lds_bytes=4096;
    REQUIRE_THROWS_MATCHES(k::detail::generate_ordinary(narrow,"test_ordinary_narrow",456),
                           std::invalid_argument,
                           Catch::Matchers::Message("ordinary LDS allocation does not match reduction layout"));
}

TEST_CASE("K1 staging uses the configured LDS offsets") {
    const auto staging=k1_staging(false);
    REQUIRE(staging.lds.base==1280);
    REQUIRE(staging.lds.bias==0);
    REQUIRE(staging.lds.scale==256);
}
