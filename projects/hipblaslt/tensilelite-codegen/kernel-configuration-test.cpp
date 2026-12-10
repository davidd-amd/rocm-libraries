// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"
#include "grouped-scalar-test-model.hpp"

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

} // namespace

int main() {
    const auto& config=k::describe(k::k0_request);
    assert(config.workgroup.threads()==256 && config.wavefront==64);
    check_tile_origin(config,96);
    check_mfma(config,10,6);
    check_external_selection(config,228,1);
    const auto arguments=k::launch_arguments(config.arguments);
    assert(arguments.slots.size()==33 && arguments.segment_bytes==176);
    auto invalid=config;
    invalid.mfma.k=32;
    assert(c::validate_configuration(invalid)=="MFMA shape");
    invalid=config; invalid.workgroup.x=256;
    assert(c::validate_configuration(invalid)=="workgroup");
    invalid=config; invalid.tile[0]=16;
    assert(c::validate_configuration(invalid)=="macro tile or matrix wave group");
    invalid=config; invalid.arguments=static_cast<c::LaunchAbi>(4);
    assert(c::validate_configuration(invalid)=="argument layout");
    assert(std::holds_alternative<k::generation_error>(k::generate({"bogus","gfx950",64})));
    assert(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx1100",64})));
    assert(std::holds_alternative<k::generation_error>(k::generate({"k0","gfx950",32})));
}
