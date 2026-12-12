// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-main-loop.hpp"
#include "../reduction-no-load.hpp"
#include "k0-batch-transport.hpp"
#include "k0-reduction-lds.hpp"
#include "k0-reduction-tail.hpp"

namespace tensilelite::codegen::k0 {

struct ReductionPrograms {
    ReferenceProgram ordinary_lds, grouped_lds, first_prefetch, shadow_init;
    ReferenceProgram main_prep, main_schedule, optimized_no_load;
    ReductionTailTransition transition;
    TailReductionPrograms tail;
    AccumulatorRange accumulators;
};

struct ReductionTraversal {
    BatchReadBinding full_steps, tail_steps, consumed_tail_steps, summation_size;
};

inline ReductionPrograms emit_reduction(const RoutedArguments& ordinary,const RoutedArguments& grouped,
                                        const KernelEntryBindings& entry,const BatchAddresses& bases,
                                        const ReductionTraversal& traversal,AccumulatorRange accumulators,
                                        const kernel::configuration& config=app::k0_configuration) {
    const auto aliases=batch_read_aliases();
    const auto bind=[&](std::string_view name,unsigned width=1) {
        auto reg=resolve_reference_alias(aliases,name);
        if(reg.width<width) throw std::invalid_argument("schedule binding is narrower than requested");
        reg.width=width;
        return BatchReadBinding{reg,name};
    };
    auto ordinary_lds=emit_lds_setup(ordinary.fields,false,config);
    auto grouped_lds=emit_lds_setup(grouped.fields,true,config);
    const std::array tensors{
        PrefetchTensor{bind("vgprG2LA",4),{bases.read_vector_offsets[0],"vgprGlobalReadOffsetA"},
            {bases.descriptors[0],"sgprSrdA"},{bases.read_scalar_offsets[0],"sgprScalarGlobalReadOffsetA"}},
        PrefetchTensor{bind("vgprG2LB",4),{bases.read_vector_offsets[1],"vgprGlobalReadOffsetB"},
            {bases.descriptors[1],"sgprSrdB"},{bases.read_scalar_offsets[1],"sgprScalarGlobalReadOffsetB"}}};
    const ReductionSchedule schedule{
        {tensors[0].staging,tensors[1].staging},
        {{{ordinary_lds.write_addresses[0],"vgprLocalWriteAddrA"},{ordinary_lds.write_addresses[1],"vgprLocalWriteAddrB"}}},
        {{{ordinary_lds.read_addresses[0],"vgprLocalReadAddrA"},{ordinary_lds.read_addresses[1],"vgprLocalReadAddrB"}}},
        {{{bind("vgprValuA_X0_I0",2),bind("vgprValuB_X0_I0",2),bind("vgprValuB_X0_I0_D1",2)},
          {bind("vgprValuA_X1_I0",2),bind("vgprValuB_X1_I0",2),bind("vgprValuB_X1_I0_D1",2)}}},
        accumulators,{{544,576},{32,1152},{16,512},64}};
    const ReductionMainInputs main{traversal.full_steps,s(72,2),s(74)};
    const OptimizedNoLoadInputs no_load{
        {entry.split_config,"sgprGSU"},{ordinary.fields.alpha,"sgprAlpha"},{ordinary.fields.beta,"sgprBeta"},
        traversal.summation_size,
        {{{ordinary.fields.m,"sgprSizeI"},{ordinary.fields.n,"sgprSizeJ"}}},
        {{{entry.workgroups.part(0),"sgprWorkGroup0"},{entry.workgroups.part(1),"sgprWorkGroup1"}}},
        {{{tile_counts[0],"sgprNumWorkGroups0"},{tile_counts[1],"sgprNumWorkGroups1"}}},s(8),s(72),s(73)};
    constexpr std::string_view shadow="label_ShadowInitStart";
    auto transition=emit_ordinary_no_load(schedule);
    auto tail_regs=reduction_tail_registers(accumulators);
    auto tail_names=reduction_tail_names();
    tail_regs.loop_count=traversal.tail_steps.reg;
    tail_regs.local_increments=traversal.consumed_tail_steps.reg;
    tail_regs.summation_size=traversal.summation_size.reg;
    tail_names.loop_count=traversal.tail_steps.alias;
    tail_names.local_increments=traversal.consumed_tail_steps.alias;
    tail_regs.a.global_values=std::get<Reg>(transition.staging_aliases[0].value);
    tail_regs.b.global_values=std::get<Reg>(transition.staging_aliases[2].value);
    for(unsigned tensor=0;tensor<2;++tensor) {
        auto& registers=tensor?tail_regs.b:tail_regs.a;
        registers.global_offset=tensors[tensor].vector_offset.reg;
        registers.srd=tensors[tensor].descriptor.reg;
        registers.scalar_offsets=tensors[tensor].scalar_offsets.reg;
        registers.local_write=schedule.local_write[tensor].reg;
        registers.local_read=schedule.local_read[tensor].reg;
        registers.write_pitch=schedule.geometry.write_pitch[tensor];
    }
    return {std::move(ordinary_lds.instructions),std::move(grouped_lds.instructions),
        emit_first_prefetch(tensors,main.loop_count,shadow),emit_shadow_init(shadow,1),
        emit_reduction_main_prep(schedule,{tensors},main),emit_reduction_main_schedule(schedule,{tensors},main),
        emit_optimized_no_load(schedule,no_load,{tensors},main),std::move(transition),
        emit_reduction_tail(tail_regs,tail_names),accumulators};
}

}
