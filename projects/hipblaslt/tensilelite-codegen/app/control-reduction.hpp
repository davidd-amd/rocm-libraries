// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-no-load.hpp"
#include "../split-counts.hpp"
#include "../stagger-advance.hpp"
#include "../stagger-tail.hpp"
#include "control-launch.hpp"
#include "k0-reduction-tail.hpp"

namespace tensilelite::codegen::control {

inline constexpr std::array prefetch_tensors{
    PrefetchTensor{{staging_registers[0],"vgprG2LA"},
        {entry_aliases.global_read_a,"vgprGlobalReadOffsetA"},{s(48,4),"sgprSrdA"},
        {scalar_offsets[0],"sgprScalarGlobalReadOffsetA"}},
    PrefetchTensor{{staging_registers[1],"vgprG2LB"},
        {entry_aliases.global_read_b,"vgprGlobalReadOffsetB"},{s(52,4),"sgprSrdB"},
        {scalar_offsets[1],"sgprScalarGlobalReadOffsetB"}}};

inline constexpr auto reduction_geometry=[] {
    const auto& config=app::k0_16x16_configuration;
    const auto g=k0::ordinary_lds_geometry(config,lds_layout);
    const auto a=g.tensor[0];
    const auto b=g.tensor[1];
    const auto write_pitch=config.max_workgroup_size*g.element_bytes;
    const std::array read_elements{config.mfma[2],config.mfma[2]*g.macro_tile[1]};
    const auto read_a=read_elements[0]*g.element_bytes;
    const auto read_b=read_elements[1]*g.element_bytes;
    return ReductionLocalGeometry{
        {write_pitch+write_pitch/a.padding_block*a.padding,write_pitch},
        {read_a,read_b+read_b/b.padding_block*b.padding},read_elements,
        g.macro_tile[1]*g.element_bytes,g.macro_tile[0],{0,b.padding_block},{0,b.padding}};
}();

inline constexpr AccumulatorRange reduction_accumulators{0,4};
inline constexpr ReductionSchedule reduction_schedule{
    {prefetch_tensors[0].staging,prefetch_tensors[1].staging},
    {{{entry_aliases.local_write_a,"vgprLocalWriteAddrA"},{entry_aliases.local_write_b,"vgprLocalWriteAddrB"}}},
    {{{entry_aliases.local_read_a,"vgprLocalReadAddrA"},{entry_aliases.local_read_b,"vgprLocalReadAddrB"}}},
    {{{{v(6,2),"vgprValuA_X0_I0"},{v(10,2),"vgprValuB_X0_I0"},{v(14,2),"vgprValuB_X0_I0_D1"}},
      {{v(8,2),"vgprValuA_X1_I0"},{v(12,2),"vgprValuB_X1_I0"},{v(16,2),"vgprValuB_X1_I0_D1"}}}},
    reduction_accumulators,reduction_geometry};

inline constexpr ReductionMainInputs reduction_main{
    {s(12),"sgprLoopCounterL"},s(terminal_scalar_scratch.first,2),s(terminal_scalar_scratch.first+2),
    lds_layout.bank_bytes,
    "label_PrefetchGlobalLastIterEnd","label_LoopBeginL","label_LoopEndL","label_toPGR1",
    app::k0_16x16_configuration.max_workgroup_size,true};

inline constexpr StaggerAdvanceInputs reduction_stagger{
    reduction_main.loop_count,{s(47),"sgprStaggerUIter"},
    {{{prefetch_tensors[0].descriptor,{s(56,2),"sgprShadowLimitA"},
       {s(60,2),"sgprWrapUA"},{s(64),"sgprGlobalReadIncsA"}},
      {prefetch_tensors[1].descriptor,{s(58,2),"sgprShadowLimitB"},
       {s(62,2),"sgprWrapUB"},{s(65),"sgprGlobalReadIncsB"}}}}};

inline constexpr OptimizedNoLoadInputs reduction_no_load{
    {s(46),"sgprGSU"},{s(36),"sgprAlpha"},{s(37),"sgprBeta"},{s(27),"sgprSizesSum"},
    {{{s(24),"sgprSizeI"},{s(25),"sgprSizeJ"}}},
    {{{s(2),"sgprWorkGroup0"},{s(3),"sgprWorkGroup1"}}},
    {{{s(14),"sgprNumWorkGroups0"},{s(15),"sgprNumWorkGroups1"}}},
    s(8),s(terminal_scalar_scratch.first),s(terminal_scalar_scratch.first+1),
    app::k0_16x16_configuration.macro_tile,app::k0_16x16_configuration.depth_u};

inline constexpr BatchReadBinding reduction_split{s(6,2),"sgprGSUSumIdx"};
inline constexpr BatchReadBinding reduction_saved_count{s(13),"sgprOrigLoopCounter"};
inline constexpr BatchReadBinding reduction_size_k{s(27),"sgprSizeL"};
inline constexpr BatchReadBinding reduction_serial{entry_registers.serial,"vgprSerial"};

inline std::vector<ReferenceAlias> reduction_aliases(std::span<const ReferenceAlias> initial={}) {
    std::vector<ReferenceAlias> aliases(initial.begin(),initial.end());
    const auto include=[&](std::string_view name,auto value) {
        if(std::ranges::find(aliases,name,&ReferenceAlias::name)==aliases.end())
            aliases.push_back({std::string(name),value});
    };
    const auto register_alias=[&](BatchReadBinding binding) { include(binding.alias,binding.reg); };

    include("BufferLimit",std::int64_t{0xffffffffu});
    register_alias(reduction_main.loop_count);
    register_alias(reduction_stagger.wrap_iteration);
    for(const auto& tensor:prefetch_tensors) {
        register_alias(tensor.staging);
        register_alias(tensor.vector_offset);
        register_alias(tensor.descriptor);
        register_alias(tensor.scalar_offsets);
    }
    for(const auto& address:reduction_schedule.local_write) register_alias(address);
    for(const auto& address:reduction_schedule.local_read) register_alias(address);
    for(const auto& pack:reduction_schedule.buffers) {
        register_alias(pack.a);
        register_alias(pack.b);
        register_alias(pack.b_high);
    }
    for(const auto& read:reduction_stagger.reads) {
        register_alias(read.shadow_limit);
        register_alias(read.wrap);
        register_alias(read.increment);
    }
    for(const auto& scalar:{reduction_no_load.split,reduction_no_load.alpha,reduction_no_load.beta,
        reduction_no_load.k,reduction_split,reduction_saved_count,reduction_size_k,reduction_serial})
        register_alias(scalar);
    for(const auto& roles:{reduction_no_load.sizes,reduction_no_load.groups,reduction_no_load.group_counts})
        for(const auto& scalar:roles) register_alias(scalar);
    return aliases;
}

inline void write_main_reduction(std::ostream& out,std::span<const ReferenceAlias> initial={}) {
    const auto aliases=reduction_aliases(initial);
    const ReductionTransfers transfers{prefetch_tensors};
    render_reference_program(out,emit_reduction_main_prep(reduction_schedule,transfers,reduction_main),aliases);
    render_reference_program(out,emit_stagger_advance(reduction_stagger,{reduction_main.far_branch_pc},
        StaggerAdvanceSite::FirstScheduledLoop),aliases);
    render_reference_program(out,emit_reduction_main_schedule(reduction_schedule,transfers,reduction_main),aliases);
    render_reference_program(out,emit_stagger_advance(reduction_stagger,{reduction_main.far_branch_pc},
        StaggerAdvanceSite::SecondScheduledLoop),aliases);
    render_reference_program(out,emit_optimized_no_load(reduction_schedule,reduction_no_load,transfers,reduction_main),
        aliases);
}

inline constexpr TailReductionRegisters reduction_tail_bindings() {
    const auto& a=prefetch_tensors[0];
    const auto& b=prefetch_tensors[1];
    const auto& geometry=reduction_schedule.geometry;
    const auto local_write=reduction_schedule.local_write;
    const auto local_read=reduction_schedule.local_read;
    const auto values=reduction_schedule.buffers.front();
    const auto staging_a=values.a.reg.first;
    const auto staging_b=staging_a+a.staging.reg.width;
    const auto read_b=geometry.read_buffer_elements[1]*ordinary_element_bytes;
    return {
        {v(staging_a,a.staging.reg.width),a.vector_offset.reg,a.descriptor.reg,a.scalar_offsets.reg,
         local_write[0].reg,local_read[0].reg,v(values.a.reg.first,4),geometry.write_pitch[0],0,geometry.read_buffer_offset[0],0},
        {v(staging_b,b.staging.reg.width),b.vector_offset.reg,b.descriptor.reg,b.scalar_offsets.reg,
         local_write[1].reg,local_read[1].reg,v(values.b.reg.first,4),geometry.write_pitch[1],
         geometry.b_half_read_pitch,read_b,geometry.read_buffer_offset[1]-read_b,
         geometry.write_padding_interval[1],geometry.write_padding_bytes[1]},
        v(values.b_high.reg.first,4),reduction_main.loop_count.reg,reduction_saved_count.reg,
        reduction_size_k.reg,reduction_no_load.split_scratch,reduction_serial.reg,
        v(18),v(19),v(20,2),reduction_main.far_branch_pc,reduction_main.far_branch_offset,
        reduction_schedule.accumulators};
}

inline void write_reduction_tail(std::ostream& out,std::span<const ReferenceAlias> initial={}) {
    auto aliases=reduction_aliases(initial);
    const auto names=k0::reduction_tail_names();
    constexpr auto registers=reduction_tail_bindings();
    const std::array staging{
        BatchReadBinding{registers.a.global_values,names.a.global_values},
        BatchReadBinding{registers.b.global_values,names.b.global_values}};
    const auto transition=emit_tail_staging_reset(
        emit_ordinary_no_load_finish(reduction_schedule,reduction_main.store_priority),
        reduction_schedule.local_write,staging,0xf00000|(lds_layout.bank_bytes-1),
        release_reduction_buffers(reduction_schedule));
    render_reduction_tail_transition(out,transition,aliases);

    const auto counts=emit_split_counts({reduction_no_load.k,reduction_no_load.split,reduction_split,
                                         reduction_main.loop_count,reduction_saved_count},
        {reduction_no_load.depth_u,k0_gsu_encoding,"label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},
        {s(16),v(6),v(7),s(terminal_scalar_scratch.first),s(terminal_scalar_scratch.first+1),
         s(terminal_scalar_scratch.first+2),v(22),v(23)});
    const std::array stagger_tensors{
        StaggerTailTensor{'A',reduction_stagger.reads[0],"label_Negative_2","label_MultiplyDone_3"},
        StaggerTailTensor{'B',reduction_stagger.reads[1],"label_Negative_4","label_MultiplyDone_5"}};
    const auto stagger=emit_stagger_tail_removal(stagger_tensors,
        {reduction_stagger.wrap_iteration,reduction_main.far_branch_pc,3});
    const auto tail=emit_reduction_tail(registers,names,
        {reduction_main.lds_swap_bytes,reduction_geometry.tile_label,reduction_geometry.write_padding_interval[1],
         false,reduction_main.workgroup_size==64});
    render_reference_program(out,counts.tail_count,aliases);
    render_reference_program(out,tail.guard,aliases);
    render_reference_program(out,stagger,aliases);
    render_tail_loads_and_macs(out,tail,aliases);
}

}
