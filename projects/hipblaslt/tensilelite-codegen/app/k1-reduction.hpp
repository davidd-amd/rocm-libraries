// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-main-loop.hpp"
#include "../reduction-no-load.hpp"
#include "../split-counts.hpp"
#include "../split-read.hpp"
#include "../stagger-advance.hpp"
#include "../stagger-start.hpp"
#include "k1-configuration.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr std::array vector_tensors{
    VectorPrefetchTensor{{v(18,4),"vgprG2LA"},{v(0,2),"vgprGlobalReadOffsetA"},
        {s(48,4),"sgprSrdA"},{v(3),"vgprLocalWriteAddrA"},2,544},
    VectorPrefetchTensor{{v(22,4),"vgprG2LB"},{v(2),"vgprGlobalReadOffsetB"},
        {s(52,4),"sgprSrdB"},{v(4),"vgprLocalWriteAddrB"},4,0}};

inline constexpr ReductionSchedule schedule{
    {vector_tensors[0].staging,vector_tensors[1].staging},
    {vector_tensors[0].local_write,vector_tensors[1].local_write},
    {{{v(26),"vgprLocalReadAddrA"},{v(5),"vgprLocalReadAddrB"}}},
    {{{{v(6,2),"vgprValuA_X0_I0"},{v(10,2),"vgprValuB_X0_I0"},{v(14,2),"vgprValuB_X0_I0_D1"}},
      {{v(8,2),"vgprValuA_X1_I0"},{v(12,2),"vgprValuB_X1_I0"},{v(16,2),"vgprValuB_X1_I0_D1"}}}},
    {0,4},{{544,0},{32,640},{16,256},32,app::k1_configuration.macro_tile[0]},ReductionOperandOrder::AThenB};

inline constexpr ReductionMainInputs main_inputs{
    {s(12),"sgprLoopCounterL"},s(66,2),s(68),0x1000,
    "label_PrefetchGlobalLastIterEnd","label_LoopBeginL","label_LoopEndL","label_toPGR1",
    app::k1_configuration.max_workgroup_size,false};

inline constexpr StaggerAdvanceInputs stagger_inputs{
    main_inputs.loop_count,{s(47),"sgprStaggerUIter"},
    {{{vector_tensors[0].descriptor,{s(56,2),"sgprShadowLimitA"},
       {s(60,2),"sgprWrapUA"},{s(64),"sgprGlobalReadIncsA"}},
      {vector_tensors[1].descriptor,{s(58,2),"sgprShadowLimitB"},
       {s(62,2),"sgprWrapUB"},{s(65),"sgprGlobalReadIncsB"}}}}};

inline constexpr OptimizedNoLoadInputs no_load_inputs{
    {s(46),"sgprGSU"},{s(36),"sgprAlpha"},{s(37),"sgprBeta"},{s(27),"sgprSizesSum"},
    {{{s(24),"sgprSizeI"},{s(25),"sgprSizeJ"}}},
    {{{s(2),"sgprWorkGroup0"},{s(3),"sgprWorkGroup1"}}},
    {{{s(14),"sgprNumWorkGroups0"},{s(15),"sgprNumWorkGroups1"}}},
    s(8),s(66),s(67),app::k1_configuration.macro_tile,app::k1_configuration.depth_u};
inline constexpr BatchReadBinding split_index{s(6,2),"sgprGSUSumIdx"};
inline constexpr BatchReadBinding original_loop_count{s(13),"sgprOrigLoopCounter"};
inline constexpr BatchReadBinding packed_stagger{s(10),"sgprStaggerU"};
inline constexpr BatchReadBinding stride_bk{s(34),"sgprStrideBL"};
inline constexpr BatchReadBinding batch{s(4),"sgprWorkGroup2"};

inline std::vector<ReferenceAlias> reduction_aliases() {
    std::vector<ReferenceAlias> aliases{{"BufferLimit",std::int64_t{0xffffffffu}}};
    const auto include=[&](BatchReadBinding binding) {
        aliases.push_back({std::string(binding.alias),binding.reg});
    };
    include(main_inputs.loop_count);
    include(stagger_inputs.wrap_iteration);
    for(const auto& tensor:vector_tensors) {
        include(tensor.staging);
        include(tensor.vector_offsets);
        include(tensor.descriptor);
        include(tensor.local_write);
    }
    for(const auto& address:schedule.local_read) include(address);
    for(const auto& pack:schedule.buffers) {
        include(pack.a);
        include(pack.b);
        include(pack.b_high);
    }
    for(const auto& read:stagger_inputs.reads) {
        include(read.shadow_limit);
        include(read.wrap);
        include(read.increment);
    }
    for(const auto& scalar:{no_load_inputs.split,no_load_inputs.alpha,no_load_inputs.beta,no_load_inputs.k,
        split_index,original_loop_count,packed_stagger,stride_bk,batch})
        include(scalar);
    for(const auto& roles:{no_load_inputs.sizes,no_load_inputs.groups,no_load_inputs.group_counts})
        for(const auto& scalar:roles) include(scalar);
    return aliases;
}

inline void write_reduction_setup(std::ostream& out,const MappedTile& tile) {
    constexpr unsigned depth=app::k1_configuration.depth_u;
    constexpr std::array increments{
        SplitReadIncrement{stagger_inputs.reads[0].increment,2},
        SplitReadIncrement{stagger_inputs.reads[1].increment,2,stride_bk}};
    const auto counts=emit_split_counts({no_load_inputs.k,no_load_inputs.split,split_index,
                                        main_inputs.loop_count,original_loop_count},
        {depth,k0_gsu_encoding,"label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},
        {s(16),v(6),v(7),s(66),s(67),s(68),v(14),v(15)});
    const auto stagger=emit_stagger_initialization(tile,
        {packed_stagger,original_loop_count,main_inputs.loop_count,no_load_inputs.group_counts[0],
         stagger_inputs.reads,2},{s(16,2),s(18),s(19),stagger_inputs.wrap_iteration});
    const auto aliases=reduction_aliases();
    out<<'\n';
    render_reference_program(out,emit_split_read_increments({no_load_inputs.split,depth,k0_gsu_encoding,
        increments},s(16,2)),aliases);
    render_reference_program(out,counts.full_count,aliases);
    render_reference_program(out,stagger.instructions,aliases);
}

inline void write_reduction_setup(std::ostream& out) {
    write_reduction_setup(out,{{},no_load_inputs.groups[0].reg,no_load_inputs.groups[1].reg,batch.reg});
}

inline void write_main_reduction(std::ostream& out) {
    const auto aliases=reduction_aliases();
    const ReductionTransfers transfers{vector_tensors};
    render_reference_program(out,emit_reduction_main_prep(schedule,transfers,main_inputs),aliases);
    render_reference_program(out,emit_stagger_advance(stagger_inputs,{main_inputs.far_branch_pc},
        StaggerAdvanceSite::FirstScheduledLoop),aliases);
    render_reference_program(out,emit_reduction_main_schedule(schedule,transfers,main_inputs),aliases);
}

inline void write_optimized_no_load(std::ostream& out) {
    const auto aliases=reduction_aliases();
    render_reference_program(out,emit_stagger_advance(stagger_inputs,{main_inputs.far_branch_pc},
        StaggerAdvanceSite::SecondScheduledLoop),aliases);
    render_reference_program(out,emit_optimized_no_load(schedule,no_load_inputs,{vector_tensors},main_inputs),aliases);
}

inline void write_ordinary_no_load(std::ostream& out) {
    render_reference_program(out,emit_ordinary_no_load_finish(schedule,main_inputs.store_priority),reduction_aliases());
    out<<release_reduction_buffers(schedule);
}

}
