// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-output-variant.hpp"

#include <cassert>

namespace {
namespace cg=tensilelite::codegen;

void expect_register(const cg::Operand& operand,cg::Reg expected) {
    const auto actual=std::get<cg::Reg>(operand);
    assert(actual.bank==expected.bank && actual.first==expected.first && actual.width==expected.width);
}

void check_epilogue_loads(const cg::OutputSetup& setup,cg::Reg kernarg,bool ordinary) {
    struct ExpectedLoad { unsigned destination,width; std::int64_t offset; };
    constexpr std::array expected{ExpectedLoad{48,8,88},ExpectedLoad{56,1,120},ExpectedLoad{48,4,144},
        ExpectedLoad{52,2,160},ExpectedLoad{54,2,184},ExpectedLoad{56,1,192}};
    std::size_t loads=0;
    bool masks_argument_type=false,skips_split=false;
    for(const auto& node:setup.arguments.instructions.nodes()) {
        const auto* instruction=std::get_if<cg::Instruction>(&node);
        if(!instruction) continue;
        const auto& [opcode,args]=*instruction;
        if(opcode.starts_with("s_load_dword")) {
            const auto& load=expected.at(loads++);
            expect_register(args.at(0),cg::s(load.destination,load.width));
            expect_register(args.at(1),kernarg);
            assert(std::get<std::int64_t>(args.at(2))==load.offset);
        }
        if(opcode=="s_and_b32" && std::get<std::int64_t>(args.at(2))==0xff) masks_argument_type=true;
        if(opcode=="s_cbranch_scc0" && std::get<std::string>(args.at(0))=="label_GSU_4") skips_split=true;
    }
    assert(loads==expected.size() && masks_argument_type && skips_split==ordinary);
}

void check_bias_and_scale(const cg::OutputSetup& setup) {
    const auto& program=setup.scale_and_bias;
    const auto& nodes=program.instructions.nodes();
    unsigned writes=0,fallbacks=0,fp16_bias_loads=0,fp16_conversions=0;
    assert(setup.bias_lds_offset==0 && setup.scale_lds_offset==1024);
    for(std::size_t i=0;i<nodes.size();++i) {
        const auto* instruction=std::get_if<cg::Instruction>(&nodes[i]);
        if(!instruction) continue;
        const auto& [opcode,args]=*instruction;
        if(opcode=="buffer_load_short_d16") ++fp16_bias_loads;
        if(opcode=="v_cvt_f32_f16") ++fp16_conversions;
        if(opcode=="ds_write_b32") {
            const bool scale=writes++%2==1;
            assert(program.formats.at(i).instruction_modifier==(scale?"offset:1024":"offset:0"));
            expect_register(args.at(1),cg::v(scale?5:4));
            if(scale) assert(std::get<cg::Instruction>(nodes.at(i-1)).opcode=="v_cndmask_b32");
        }
        if(opcode=="v_cndmask_b32") {
            assert(std::get<std::string>(args.at(1))=="1.0");
            expect_register(args.at(3),setup.epilogue.address_scale.reg);
            const auto& compare=std::get<cg::Instruction>(nodes.at(i-2));
            assert(compare.opcode=="v_cmp_gt_u32");
            expect_register(compare.operands.at(1),setup.epilogue.srd_scale.reg.part(2));
            assert(std::get<std::int64_t>(compare.operands.at(2))==0);
            ++fallbacks;
        }
    }
    assert(writes==4 && fallbacks==2 && fp16_bias_loads==1 && fp16_conversions==1);
}

void check_optimized_output(const cg::OutputSetup& setup,const cg::MappedTile& tile,const cg::RoutedFields& fields) {
    const auto output=cg::k0::emit_optimized_output(setup,tile,fields);
    constexpr std::array<std::int64_t,6> activation_ids{0,3,5,6,11,13};
    std::size_t dispatches=0,copies=0,stores=0,scaled=0,biased=0;
    const auto& nodes=output.instructions.nodes();
    for(const auto& node:nodes) {
        const auto* instruction=std::get_if<cg::Instruction>(&node);
        if(!instruction) continue;
        const auto& [opcode,args]=*instruction;
        if(opcode=="s_cmpk_eq_u32") {
            expect_register(args.at(0),setup.epilogue.activation_type.reg);
            assert(std::get<std::int64_t>(args.at(1))==activation_ids.at(dispatches++));
        } else if(opcode=="v_accvgpr_read_b32") {
            const auto index=setup.accumulators.first+copies%setup.accumulators.width;
            assert(std::get<std::string>(args.at(1))=="acc"+std::to_string(index));
            expect_register(args.at(0),cg::v(10+copies++%2));
        } else if(opcode=="v_mul_f32" && std::holds_alternative<cg::Reg>(args.at(1))) {
            const auto factor=std::get<cg::Reg>(args.at(1));
            if(factor.bank==cg::Bank::Vector && factor.first==13) {
                assert(scaled==biased);
                ++scaled;
            }
        } else if(opcode=="v_add_f32" && std::holds_alternative<cg::Reg>(args.at(1))) {
            const auto addend=std::get<cg::Reg>(args.at(1));
            if(addend.bank==cg::Bank::Vector && addend.first==12) {
                ++biased;
                assert(scaled==biased);
            }
        } else if(opcode=="buffer_store_dword") {
            assert(biased==stores+1);
            expect_register(args.at(0),cg::v(10+stores++%2));
            expect_register(args.at(1),cg::v(7));
            expect_register(args.at(2),setup.descriptor_d);
        }
    }
    assert(dispatches==activation_ids.size() && stores==24 && copies==stores && scaled==stores);
    assert(std::get<cg::Instruction>(nodes.back()).opcode=="s_endpgm");
}
}

int main() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    const auto route=cg::k0::emit_grouped_route(entry);
    const auto& fields=route.packed_arguments.fields;
    const auto grid=cg::k0::emit_launch_grid(entry,route.selected,fields);
    const auto split=cg::k0::emit_split_partition(grid.ordinary,entry,fields,{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)});
    const cg::OutputBatchAddresses descriptors{{},cg::k0::output_batch_registers.srd_c,cg::k0::output_batch_registers.srd_d};
    constexpr cg::AccumulatorRange accumulators{8,4};
    const auto ordinary=cg::k0::emit_output_setup(accumulators,descriptors,split.tile,fields,entry,cg::OutputSetupRoute::Ordinary);
    const auto optimized=cg::k0::emit_output_setup(accumulators,descriptors,split.tile,fields,entry,cg::OutputSetupRoute::OptimizedNoLoad);
    check_epilogue_loads(ordinary,entry.kernarg,true);
    check_epilogue_loads(optimized,entry.kernarg,false);
    check_bias_and_scale(ordinary);
    check_bias_and_scale(optimized);
    check_optimized_output(optimized,split.tile,fields);

    auto overlapping=descriptors;
    overlapping.d=ordinary.epilogue.srd_scale.reg;
    try {
        (void)cg::k0::emit_output_setup(accumulators,overlapping,split.tile,fields,entry,
                                       cg::OutputSetupRoute::Ordinary);
        assert(false && "scale staging overlaps the live D descriptor");
    } catch(const std::invalid_argument&) {}
}
