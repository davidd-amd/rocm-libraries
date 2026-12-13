// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../stagger-advance.hpp"
#include "../stagger-start.hpp"
#include "../stagger-tail.hpp"
#include "k0-batch-transport.hpp"

namespace tensilelite::codegen::k0 {

struct ReductionTraversal {
    BatchReadBinding full_steps, tail_steps, consumed_tail_steps, summation_size;
};

struct StaggerTraversal {
    ReferenceProgram initialization, first_prefetch_advance, first_scheduled_advance;
    ReferenceProgram second_scheduled_advance, tail_removal;
    BatchReadBinding wrap_iteration;
    ReductionTraversal reduction;
};

inline StaggerTraversal emit_stagger_traversal(const MappedTile& tile,const BatchAddresses& bases,
                                              const ReductionTraversal& loop,BatchReadBinding original_steps,
    std::span<const ReferenceAlias> aliases,Reg stagger,Reg scheduled_scratch) {
    const auto bind=[&](std::string_view name) {
        return BatchReadBinding{resolve_reference_alias(aliases,name),name};
    };
    const std::array reads{
        StaggerReadBindings{{bases.descriptors[0],"sgprSrdA"},bind("sgprShadowLimitA"),
                            bind("sgprWrapUA"),bind("sgprGlobalReadIncsA")},
        StaggerReadBindings{{bases.descriptors[1],"sgprSrdB"},bind("sgprShadowLimitB"),
                            bind("sgprWrapUB"),bind("sgprGlobalReadIncsB")}};
    const auto wrap=bind("sgprStaggerUIter");
    constexpr unsigned prefetch_depth=2;
    auto setup=emit_stagger_initialization(tile,
        {{stagger,"sgprStaggerU"},original_steps,loop.full_steps,
         {tile_counts[0],"sgprNumWorkGroups0"},reads,prefetch_depth},
        {s(16,2),s(18),s(19),wrap});
    const StaggerAdvanceInputs advance{loop.full_steps,{setup.wrap_iteration,wrap.alias},reads};
    const StaggerAdvanceRegisters scheduled{scheduled_scratch};
    const std::array tail{
        StaggerTailTensor{'A',reads[0],"label_Negative_2","label_MultiplyDone_3"},
        StaggerTailTensor{'B',reads[1],"label_Negative_4","label_MultiplyDone_5"}};
    return {std::move(setup.instructions),
        emit_stagger_advance(advance,{s(16,2),s(18)},StaggerAdvanceSite::InitialPrefetch),
        emit_stagger_advance(advance,scheduled,StaggerAdvanceSite::FirstScheduledLoop),
        emit_stagger_advance(advance,scheduled,StaggerAdvanceSite::SecondScheduledLoop),
        emit_stagger_tail_removal(tail,{advance.wrap_iteration,scheduled.increment_pair,setup.prefetch_adjustment+1}),
        advance.wrap_iteration,loop};
}

inline StaggerTraversal emit_stagger_traversal(const MappedTile& tile,const BatchAddresses& bases,
                                              const ReductionTraversal& loop,BatchReadBinding original_steps) {
    return emit_stagger_traversal(tile,bases,loop,original_steps,batch_read_aliases(),entry_registers.stagger,s(72,2));
}

}
