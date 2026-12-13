// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-no-load.hpp"
#include "k0-reduction-tail.hpp"
#include "k0-stagger.hpp"
#include "ordinary-launch.hpp"

namespace tensilelite::codegen::ordinary {

struct ReductionPrograms {
    ReferenceProgram first_prefetch, shadow_init;
    ReferenceProgram main_prep, main_schedule, optimized_no_load;
    ReductionTailTransition transition;
    TailReductionPrograms tail;
    AccumulatorRange accumulators;
};

inline ReductionPrograms emit_reduction(const RoutedFields& fields,const KernelEntryBindings& entry,
    const k0::BatchAddresses& bases,const k0::ReductionTraversal& traversal,AccumulatorRange accumulators,
    const kernel::configuration& config,const LaunchBindings& bindings) {
    const std::array tensors{
        PrefetchTensor{{bindings.staging[0],"vgprG2LA"},
            {bases.read_vector_offsets[0],"vgprGlobalReadOffsetA"},{bases.descriptors[0],"sgprSrdA"},
            {bases.read_scalar_offsets[0],"sgprScalarGlobalReadOffsetA"}},
        PrefetchTensor{{bindings.staging[1],"vgprG2LB"},
            {bases.read_vector_offsets[1],"vgprGlobalReadOffsetB"},{bases.descriptors[1],"sgprSrdB"},
            {bases.read_scalar_offsets[1],"sgprScalarGlobalReadOffsetB"}}};
    const auto& aliases=bindings.aliases;
    const auto lds=k0::ordinary_lds_geometry(config,bindings.lds);
    const auto padded=[](unsigned bytes,const LdsTensorGeometry& tensor) {
        return bytes+bytes/tensor.padding_block*tensor.padding;
    };
    const auto write_pitch=config.max_workgroup_size*lds.element_bytes;
    const std::array read_elements{config.mfma[2],config.mfma[2]*lds.macro_tile[1]};
    const auto read_a=read_elements[0]*lds.element_bytes;
    const auto read_b=read_elements[1]*lds.element_bytes;
    const auto b_padding_interval=lds.tensor[1].padding_block;
    const auto b_padding_bytes=lds.tensor[1].padding;
    const ReductionLocalGeometry geometry{
        {padded(write_pitch,lds.tensor[0]),write_pitch},
        {read_a,padded(read_b,lds.tensor[1])},read_elements,lds.macro_tile[1]*lds.element_bytes,
        lds.macro_tile[0],{0,b_padding_interval},{0,b_padding_bytes}};
    constexpr auto values=gfx950_value_register_first;
    const ReductionSchedule schedule{
        {tensors[0].staging,tensors[1].staging},
        {{{aliases.local_write_a,"vgprLocalWriteAddrA"},{aliases.local_write_b,"vgprLocalWriteAddrB"}}},
        {{{aliases.local_read_a,"vgprLocalReadAddrA"},{aliases.local_read_b,"vgprLocalReadAddrB"}}},
        {{{{v(values,2),"vgprValuA_X0_I0"},{v(values+4,2),"vgprValuB_X0_I0"},{v(values+8,2),"vgprValuB_X0_I0_D1"}},
          {{v(values+2,2),"vgprValuA_X1_I0"},{v(values+6,2),"vgprValuB_X1_I0"},{v(values+10,2),"vgprValuB_X1_I0_D1"}}}},
        accumulators,geometry};
    const auto scratch=bindings.terminal_scalar_scratch;
    const ReductionMainInputs main{.loop_count=traversal.full_steps,.far_branch_pc=s(scratch.first,2),
        .far_branch_offset=scratch.part(2),.lds_swap_bytes=bindings.lds.bank_bytes,
        .workgroup_size=config.max_workgroup_size};
    const OptimizedNoLoadInputs no_load{
        {entry.split_config,"sgprGSU"},{fields.alpha,"sgprAlpha"},{fields.beta,"sgprBeta"},traversal.summation_size,
        {{{fields.m,"sgprSizeI"},{fields.n,"sgprSizeJ"}}},
        {{{entry.workgroups.part(0),"sgprWorkGroup0"},{entry.workgroups.part(1),"sgprWorkGroup1"}}},
        {{{k0::tile_counts[0],"sgprNumWorkGroups0"},{k0::tile_counts[1],"sgprNumWorkGroups1"}}},
        s(8),scratch.part(0),scratch.part(1),config.macro_tile,config.depth_u};

    auto transition=emit_ordinary_no_load(schedule,main,bindings.tail_staging);
    const auto tail_tensor=[&](unsigned side,Reg packed,unsigned read_pitch,unsigned read_bytes) {
        const auto& tensor=tensors[side];
        return TailTensorRegisters{bindings.tail_staging[side],tensor.vector_offset.reg,
            tensor.descriptor.reg,tensor.scalar_offsets.reg,
            schedule.local_write[side].reg,schedule.local_read[side].reg,v(packed.first,4),
            geometry.write_pitch[side],read_pitch,read_bytes,geometry.read_buffer_offset[side]-read_bytes,
            geometry.write_padding_interval[side],geometry.write_padding_bytes[side]};
    };
    const auto& pack=schedule.buffers.front();
    const auto tail_scratch_first=schedule.staging.front().reg.first;
    const TailReductionRegisters tail_regs{
        tail_tensor(0,pack.a.reg,0,read_a),tail_tensor(1,pack.b.reg,geometry.b_half_read_pitch,read_b),
        v(pack.b_high.reg.first,4),traversal.tail_steps.reg,traversal.consumed_tail_steps.reg,
        traversal.summation_size.reg,no_load.split_scratch,bindings.entry.serial,
        v(tail_scratch_first),v(tail_scratch_first+1),v(tail_scratch_first+2,2),main.far_branch_pc,main.far_branch_offset,accumulators};
    auto tail_names=k0::reduction_tail_names();
    tail_names.loop_count=traversal.tail_steps.alias;
    tail_names.local_increments=traversal.consumed_tail_steps.alias;
    const TailMacGeometry tail_geometry{bindings.lds.bank_bytes,geometry.tile_label,b_padding_interval,
        schedule.operand_order==ReductionOperandOrder::AThenB,main.workgroup_size==lds.wavefront};
    auto tail=emit_reduction_tail(tail_regs,tail_names,tail_geometry);
    constexpr std::string_view shadow="label_ShadowInitStart";
    const ReductionTransfers transfers{tensors};
    return {emit_first_prefetch(tensors,main.loop_count,shadow),emit_shadow_init(shadow,1),
        emit_reduction_main_prep(schedule,transfers,main),emit_reduction_main_schedule(schedule,transfers,main),
        emit_optimized_no_load(schedule,no_load,transfers,main),std::move(transition),std::move(tail),accumulators};
}

}
