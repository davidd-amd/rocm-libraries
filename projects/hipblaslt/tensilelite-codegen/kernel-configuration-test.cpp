// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"
#include "app/k1-descriptor.hpp"
#include "grouped-scalar-test-model.hpp"

#include <iostream>

namespace {
namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
namespace k=tensilelite::kernel;

void check_tile_origin(const c::KernelConfiguration& config,unsigned expected) {
    c::batch_detail::Writer writer;
    c::batch_detail::tile_offset(writer,c::s(18,2),{"Wg",c::s(2)},config.tile[0],nullptr);
    tensilelite::test::Machine m;
    m.write(c::s(2),3);
    m.execute(writer.assembly);
    assert(m.read(c::s(18,2))==expected);
}

void check_mfma(const c::KernelConfiguration& config,unsigned first,unsigned second) {
    c::reduction_detail::Writer writer;
    const c::ReductionOperandPairs data{{"vgprA",c::v(6,2)},{"vgprB",c::v(10,2)},{"unused",c::v(14,2)}};
    c::reduction_detail::mfma(writer,data,{0,4},2,config.mfma,config.operand_order);
    const auto& instruction=std::get<c::Instruction>(
        std::get<c::ReferenceInstructions>(writer.assembly.sections.at(0)).sequence.nodes().at(0));
    assert(instruction.opcode=="v_mfma_f32_16x16x16_f16");
    assert(std::get<c::Reg>(instruction.operands.at(1)).first==first);
    assert(std::get<c::Reg>(instruction.operands.at(2)).first==second);
}

void check_external_selection(const c::KernelConfiguration& config,unsigned second_record,unsigned global) {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto& layout=app::external_layout(config.arguments);
    const auto selection=c::emit_grouped_selection(entry.bindings,{124,layout.record_bytes},regs.selection,
        app::k0_grouped_labels,config.tile);
    const auto external=c::emit_external_arguments(selection,selection.table_base,layout,app::k0_external_registers(regs.packed.fields));
    tensilelite::test::Machine m;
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
    assert(m.execute(selection.instructions)==selection.labels.load_external);
    assert(m.read(selection.problem_index)==1 && m.read(selection.local_workgroup)==0);
    assert(m.execute(external.instructions).empty());
    m.wait();
    assert(m.read(external.grouped->record_base.range)==m.base+second_record);
    assert(m.read(external.fields.a)==0x120000);
    assert((m.loads.at(1)==std::pair{second_record,16u}));
    assert((m.loads.at(4)==std::pair{second_record+32,8u}));
}

c::OutputStaging k1_staging(bool optimized) {
    using c::s;
    using c::v;
    const c::OutputSetup setup{{},{0,4},{v(0),v(1),v(2),v(3)},
        {{{"sgprSrdC",s(20,4)},{"sgprSrdD",s(16,4)}}},
        {{"sgprAddressScaleAlphaVec",s(48,2)},{"sgprAddressBias",s(50,2)},{"sgprBiasType",s(52)},{"sgprBiasStride",s(53)},
         {"sgpractivationAlpha",s(54)},{"sgpractivationBeta",s(55)},{"sgprActivationType",s(56)},
         {"sgprSrdScaleAlphaVec",s(28,4)},{"sgprSrdBias",s(32,4)}}};
    const auto& config=app::grouped_gfx950;
    const c::OutputStagingInputs input{{"vgprSerial",v(27)},{"sgprWorkGroup0",s(2)},{"sgprWorkGroup1",s(3)},
        {"sgprWorkGroup2",s(4)},{"sgprSizeI",s(24)},{"Srd127_96",0x20000},
        optimized ? c::OutputStagingLabels{"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"}
                  : c::OutputStagingLabels{"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"},
        config.tile,{0,static_cast<unsigned>(config.workgroup.threads())*4,config.epilogue_lds_base},false};
    return c::emit_output_staging(setup,input,{v(14),v(15),v(16),v(17),v(9),s(8)},
        optimized ? c::OutputStagingEntry::optimized : c::OutputStagingEntry::after_workspace_join);
}

} // namespace

int main() {
    const auto& k0=k::describe(k::k0_request);
    const auto& k1=k::describe(k::k1_request);
    assert(k0.workgroup.threads()==256 && k1.workgroup.threads()==64);
    assert(k0.wavefront==64 && k1.wavefront==64);
    check_tile_origin(k0,96);
    check_tile_origin(k1,48);
    check_mfma(k0,10,6);
    check_mfma(k1,6,10);
    check_external_selection(k0,228,1);
    check_external_selection(k1,196,2);
    const auto original=k::launch_arguments(k0.arguments), grouped=k::launch_arguments(k1.arguments);
    assert(original.slots.size()==33 && original.segment_bytes==176);
    assert(grouped.slots.size()==29 && grouped.segment_bytes==144);
    assert(grouped.slots[8].offset==32 && grouped.slots.back().offset==136);
    for (const auto& s:grouped.slots) assert(!s.argument.name.starts_with("batchOffset"));
    const auto descriptor=app::k1_reference_descriptor;
    assert(descriptor.max_workgroup_size==64 && descriptor.wavefront==64);
    assert(descriptor.group_segment_bytes==6528 && descriptor.registers.scalar==70 && descriptor.registers.vector==44);
    auto invalid=k1;
    invalid.mfma.k=32;
    assert(c::validate_configuration(invalid)=="MFMA shape");
    invalid=k1; invalid.workgroup.x=256;
    assert(c::validate_configuration(invalid)=="workgroup");
    invalid=k1; invalid.tile[0]=32;
    assert(c::validate_configuration(invalid)=="macro tile or matrix wave group");
    invalid=k1; invalid.arguments=static_cast<c::LaunchAbi>(4);
    assert(c::validate_configuration(invalid)=="argument layout");
    assert(std::holds_alternative<k::generation_error>(k::generate({"bogus","gfx950",64})));
    assert(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx1100",64})));
    assert(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx950",32})));
    auto narrow=k0;
    narrow.tile[1]=16;
    narrow.wave_group[1]=1;
    narrow.workgroup.x=16;
    narrow.lds_bytes=7424;
    const auto replay=k::detail::generate_ordinary(narrow,"test_ordinary_narrow",456);
    assert(replay.info.arguments.slots.data()==original.slots.data());
    assert(replay.info.lds_bytes==7424 && replay.info.resources.scalar==80);
    assert(replay.info.resources.vector==53 && replay.info.resources.accumulator_offset==56);
    assert(replay.primary.source.find(".amdhsa_user_sgpr_kernarg_preload_length 11")!=std::string::npos);
    assert(replay.worker && replay.worker->math_clocks_unrolled_loop==456 && replay.worker->threads==128);
    narrow.lds_bytes=4096;
    try {
        (void)k::detail::generate_ordinary(narrow,"test_ordinary_narrow",456);
        assert(false);
    } catch (const std::invalid_argument& error) {
        assert(std::string_view(error.what())=="ordinary LDS allocation does not match reduction layout");
    }
    assert(std::holds_alternative<k::generation_error>(k::generate_product_k0("0foo")));
    const auto staging=k1_staging(false);
    assert(staging.lds.base==1280 && staging.lds.bias==0 && staging.lds.scale==256);
    std::cout<<"K0/K1 tile, workgroup, MFMA, stride and launch-layout checks passed\n";
}
