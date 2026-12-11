// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stagger-address.hpp"

namespace tensilelite::codegen {

struct StaggerAdvanceInputs {
    BatchReadBinding loop_counter, wrap_iteration;
    // Read bindings ordered by the A and B tensor roles.
    std::array<StaggerReadBindings,2> reads;
};

struct StaggerAdvanceRegisters {
    // The delta pair and optional prefetch counter must be disjoint from the live inputs.
    Reg increment_pair, prefetch_counter{};
};

enum class StaggerAdvanceSite { InitialPrefetch, FirstScheduledLoop, SecondScheduledLoop };

inline void validate_stagger_advance(const StaggerAdvanceInputs& input,
    const StaggerAdvanceRegisters& registers,bool adjust_prefetch) {
    const auto validate_binding=[](const BatchReadBinding& binding,unsigned width) {
        if(binding.alias.empty()) throw std::invalid_argument("stagger advance role lacks an alias");
        validate_stagger_scalar(binding.reg,width);
    };
    validate_binding(input.loop_counter,1);
    validate_binding(input.wrap_iteration,1);
    for(const auto& read:input.reads) {
        validate_binding(read.descriptor,4);
        validate_binding(read.shadow_limit,2);
        validate_binding(read.wrap,2);
        validate_binding(read.increment,1);
    }
    validate_stagger_scalar(registers.increment_pair,2);
    if(adjust_prefetch) validate_stagger_scalar(registers.prefetch_counter,1);
    const std::array roles{input.loop_counter.reg,input.wrap_iteration.reg,
        input.reads[0].descriptor.reg,input.reads[0].shadow_limit.reg,input.reads[0].wrap.reg,
        input.reads[0].increment.reg,input.reads[1].descriptor.reg,input.reads[1].shadow_limit.reg,
        input.reads[1].wrap.reg,input.reads[1].increment.reg,registers.increment_pair,
        registers.prefetch_counter};
    const auto active=roles.size()-unsigned(!adjust_prefetch);
    for(std::size_t i=0;i<active;++i) {
        for(std::size_t j=0;j<i;++j) {
            if(roles[i].first<roles[j].first+roles[j].width &&
               roles[j].first<roles[i].first+roles[i].width)
                throw std::invalid_argument("stagger advance register roles overlap");
        }
    }
}

inline ReferenceProgram emit_stagger_advance(const StaggerAdvanceInputs& input,
    const StaggerAdvanceRegisters& registers,StaggerAdvanceSite site) {
    const bool adjust_prefetch=site==StaggerAdvanceSite::InitialPrefetch;
    validate_stagger_advance(input,registers,adjust_prefetch);
    ReferenceProgram program;
    for(unsigned tensor=0;tensor<input.reads.size();++tensor) {
        const std::string_view name=tensor==0?"A":"B";
        std::string before=tensor==0?"":"\n";
        if(tensor==1 && site==StaggerAdvanceSite::SecondScheduledLoop)
            before+="/* Global Read IncB */\n\n";
        before+="/* global read inc "+std::string(name)+" loopL */\n";
        const auto& read=input.reads[tensor];
        if(adjust_prefetch) {
            emit_batch_read_instruction(program,"s_add_u32",
                {registers.prefetch_counter,input.loop_counter.full(),1},"// remove pf(1)",std::move(before));
            emit_batch_read_instruction(program,"s_cmp_eq_u32",
                {input.wrap_iteration.full(),registers.prefetch_counter},"// Is this wrapIter? (pf)");
        } else {
            emit_batch_read_instruction(program,"s_cmp_eq_u32",
                {input.loop_counter.full(),input.wrap_iteration.full()},"// Is this the wrapIter?",std::move(before));
        }
        const auto delta=registers.increment_pair;
        emit_batch_read_instruction(program,"s_cselect_b32",
            {delta.part(0),read.wrap.word(0),read.increment.word(0)},"// incLower <- ?");
        emit_batch_read_instruction(program,"s_cselect_b32",
            {delta.part(1),read.wrap.word(1),0},"// incUpper <- ?");
        emit_stagger_descriptor_increment(program,read,delta);
    }
    if(adjust_prefetch) program.trailer="\n";
    return program;
}

}
