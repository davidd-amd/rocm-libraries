// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-main-loop.hpp"

#include <bit>

namespace tensilelite::codegen {

struct OptimizedNoLoadInputs {
    BatchReadBinding split, alpha, beta, k;
    std::array<BatchReadBinding,2> sizes, groups, group_counts;
    Reg split_scratch, remainder, last_group;
    std::array<unsigned,2> tile{32,32};
    unsigned depth_u=32;
};

inline std::string reduction_iteration_prefix(unsigned iteration,bool last) {
    return "\n/* iter "+std::to_string(iteration)+(last?" (last unrolled loop)":"")+" */\n"
        "/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */\n"
        "/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */\n"
        "/*  mfmaIndex:"+std::to_string(iteration)+"  */\n";
}

inline std::string reduction_prefetch_summary(unsigned count,int data_at,bool skip) {
    auto result="/* numPrefetchIter="+std::to_string(count)+" */\n";
    for(const auto tensor:std::string_view("AB")) {
        const std::string axis(1,tensor);
        result+="/* dataAtIter"+axis+"="+std::to_string(data_at)+" numReadsIter"+axis+"=1 skipReadsIter"
            +axis+"="+std::to_string(skip)+" readsPerIter"+axis+"="+(tensor=='A'?"1":"4")+" */\n";
    }
    return result;
}

inline void emit_reduction_priority(ReferenceProgram& out,unsigned priority,std::string before={}) {
    emit_batch_read_instruction(out,"s_setprio",{priority},"// store optimization",std::move(before));
}

inline void emit_reduction_memory_wait(ReferenceProgram& out,unsigned writes,unsigned reads,
                                       bool first_iteration,std::string before={}) {
    const auto total=std::to_string(writes+reads);
    emit_batch_read_instruction(out,"s_waitcnt",{BatchReadOperand{reduction_lds_wait(writes+reads)}},
        "// wait for prior local read local write old=0, new="+total+" newLW="+std::to_string(writes)
            +" newLR="+std::to_string(reads)+(first_iteration?" for iteration == 0":""),std::move(before));
}

inline void emit_reduction_final_no_load(ReferenceProgram& out,const ReductionSchedule& schedule,
                                        std::string_view end,std::string before={},bool store_priority=true) {
    emit_reduction_reads(out,schedule,1,0,std::move(before)+reduction_iteration_prefix(0,true));
    if(store_priority) emit_reduction_priority(out,3);
    emit_reduction_memory_wait(out,0,5,true);
    emit_reduction_mfma(out,schedule,0);
    if(store_priority) emit_reduction_priority(out,0);
    emit_reduction_memory_wait(out,0,0,false,reduction_prefetch_summary(0,-1,true)+reduction_iteration_prefix(1,true));
    emit_reduction_mfma(out,schedule,1);
    out.label(std::string(end),{.before=reduction_prefetch_summary(0,0,false)});
}

inline void emit_optimized_no_load_guards(ReferenceProgram& out,const OptimizedNoLoadInputs& in,
                                          std::string_view ordinary,std::string_view multiple_split) {
    if(!std::has_single_bit(in.tile[0]) || !std::has_single_bit(in.tile[1]) || !std::has_single_bit(in.depth_u))
        throw std::invalid_argument("optimized no-load guard requires power-of-two tile and depth");
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(comment),std::move(before));
    };
    emit("s_and_b32",{in.split_scratch,in.split.full(),Op{0xfff,HexImmediate{}}},"// Restore GSU");
    emit("s_cmp_eq_u32",{in.split_scratch,1},"// GSU == 1 ?");
    emit("s_cbranch_scc0",{multiple_split},"// branch if GSU != 1");
    emit("s_cmpk_eq_u32",{in.beta.full(),0},"// Beta == 0","\n"+reference_banner("Opt. NoLoadLoop - Begin"));
    emit("s_cbranch_scc0",{ordinary},"// Branch if Beta is not zero");
    emit("s_cmp_eq_u32",{in.alpha.full(),Op{"1.0"}},"// Alpha == 1.0 ?","\n");
    emit("s_cbranch_scc0",{ordinary},"// branch if alpha != 1");
    for(unsigned axis=0;axis<2;++axis) {
        const auto marker=axis?"N (isSize1)":"M";
        const auto id=std::to_string(axis);
        const auto size=in.sizes[axis];
        const auto width=std::to_string(in.tile[axis]);
        emit("s_and_b32",{in.remainder,in.tile[axis]-1,size.full()},
            "// s"+std::to_string(in.remainder.first)+" = s["+std::string(size.alias)+"] % "+width,
            std::string(axis?"\n":"\n\n")+"/* Edge/NonEdge store path check ("+marker+
                "): Size % "+width+" > 0 -> Edge store; else -> NonEdge store */\n");
        emit("s_add_u32",{in.last_group,Op{-1,HexImmediate{}},in.group_counts[axis].full()});
        emit("s_cmp_ge_u32",{in.groups[axis].full(),in.last_group},"// wg"+id+" >= nwg"+id+"-1"+(axis?"":" ?"));
        emit("s_cselect_b32",{in.remainder,in.remainder,0},"// set rem");
        emit("s_cmpk_gt_u32",{in.remainder,0},"// rem > 0");
        emit("s_cbranch_scc1",{ordinary},"// jump if edges required");
    }
    emit("s_and_b32",{in.last_group,in.depth_u-1,in.k.full(true)},
        "// s"+std::to_string(in.last_group.first)+" = s["+std::string(in.k.alias)+"+0] % "+
            std::to_string(in.depth_u),"\n");
    emit("s_cmp_eq_u32",{in.last_group,0},"// numIterL == 0");
    emit("s_cbranch_scc0",{ordinary},"// skip if tail loop required");
}

inline ReferenceProgram emit_optimized_no_load(const ReductionSchedule& schedule,const OptimizedNoLoadInputs& in,
    const ReductionTransfers& transfers,const ReductionMainInputs& main) {
    transfers.validate();
    ReferenceProgram out;
    auto remaining=transfers.accesses(0)+transfers.accesses(1);
    const auto writes=remaining;
    if(main.store_priority) emit_reduction_priority(out,3);
    for(unsigned tensor=0;tensor<2;++tensor)
        for(unsigned access=0;access<transfers.accesses(tensor);++access) {
            emit_batch_read_instruction(out,"s_waitcnt",
                {BatchReadOperand{"vmcnt("+std::to_string(--remaining)+")"}},
                "// wait for global read before writing to local","/* sched write - iter 0 writesPerItem=1 */\n");
            transfers.write(out,schedule,tensor,access,0);
        }
    for(unsigned kind=0;kind<2;++kind) {
        const auto& addresses=kind?schedule.local_read:schedule.local_write;
        for(unsigned tensor=0;tensor<2;++tensor) {
            emit_reduction_swap(out,addresses[tensor],main.lds_swap_bytes,
                std::string("\n/* local ")+(kind?"read":"write")
                    +" swap offsets "+(tensor?"b":"a")+" */\n");
        }
    }
    emit_reduction_memory_wait(out,writes,5,true,"\n/* local read init pointers a */\n\n"
        "/* localReadInitPointers */\n\n/* local read init pointers b */\n\n/* localReadInitPointers */\n");
    emit_reduction_mfma(out,schedule,0);
    if(main.store_priority) emit_reduction_priority(out,0);
    emit_batch_read_instruction(out,"s_waitcnt",{BatchReadOperand{"lgkmcnt(0)"}},"// 3wait for local write",
        reduction_prefetch_summary(0,-1,true)+reduction_iteration_prefix(1,false));
    const bool wave_local=main.workgroup_size==64;
    if(!wave_local) out.emit("s_barrier",{},{.before="// Skip force waitcnt0\n",.comment="// noLoadLoop sync"});
    emit_reduction_reads(out,schedule,0,0,wave_local?"// Skip barrier: NumThreads=64noLoadLoop sync\n":"");
    emit_reduction_memory_wait(out,writes,5,false);
    emit_reduction_mfma(out,schedule,1);
    if(main.store_priority) emit_reduction_priority(out,0);
    out.label("label_toPGR1",{.before=reduction_prefetch_summary(1,0,true)});
    emit_optimized_no_load_guards(out,in,"label_OptNLL_End","label_GSU_3");
    emit_reduction_final_no_load(out,schedule,"label_toPGR1end_OptNLL",{},main.store_priority);
    return out;
}

struct ReductionTailTransition {
    ReferenceProgram instructions;
    std::array<ReferenceAlias,4> staging_aliases;
};

inline void render_reduction_tail_transition(std::ostream& out,const ReductionTailTransition& transition,
                                             std::vector<ReferenceAlias>& aliases) {
    render_reference_program(out,transition.instructions,aliases);
    render_reference_aliases(out,transition.staging_aliases);
    out<<'\n';
    for(const auto& alias:transition.staging_aliases) {
        const auto existing=std::ranges::find(aliases,alias.name,&ReferenceAlias::name);
        if(existing!=aliases.end()) *existing=alias;
        else aliases.push_back(alias);
    }
}

inline ReductionTailTransition emit_tail_staging_reset(ReferenceProgram out,
    const std::array<BatchReadBinding,2>& local_write,const std::array<BatchReadBinding,2>& staging,
    unsigned bank_mask,std::string released={}) {
    for(unsigned tensor=0;tensor<2;++tensor) {
        auto before=tensor?std::string{}:std::move(released)+reference_banner("Tail Loop");
        const auto address=local_write[tensor].full();
        emit_batch_read_instruction(out,"v_and_b32",{address,{bank_mask,HexImmediate{}},address},
            "// reset to Red",std::move(before)+"\n/* local write reset offsets "+(tensor?"b":"a")+" */\n");
    }
    const auto a=std::string(staging[0].alias);
    const auto b=std::string(staging[1].alias);
    out.trailer="/* Check out VGPR (numG2LA,numG2LB,numG2LMXSA,numG2LMXSB,numG2LMetadata) = ("
        +std::to_string(staging[0].reg.width)+","+std::to_string(staging[1].reg.width)+",0,0,0) */\n";
    return {std::move(out),{
        ReferenceAlias{a+"_BASE",staging[0].reg},ReferenceAlias{a,ReferenceRelativeAlias{a+"_BASE",0}},
        ReferenceAlias{b+"_BASE",staging[1].reg},ReferenceAlias{b,ReferenceRelativeAlias{b+"_BASE",0}}}};
}

inline ReferenceProgram emit_ordinary_no_load_finish(const ReductionSchedule& schedule,bool store_priority) {
    ReferenceProgram out;
    out.label("label_OptNLL_End");
    out.label("label_GSU_3");
    emit_reduction_final_no_load(out,schedule,"label_toPGR1end_OrdNLL",
        "\n"+reference_banner("Ord. NoLoadLoop - Begin"),store_priority);
    out.label("label_PrefetchGlobalLastIterEnd");
    return out;
}

inline std::string release_reduction_buffers(const ReductionSchedule& schedule) {
    const auto first=schedule.buffers.front().a.reg.first;
    const auto staging=schedule.staging.front().reg.first;
    const auto end=schedule.staging.back().reg.first+schedule.staging.back().reg.width;
    const auto interval=[](unsigned from,unsigned to) {
        return " ["+std::to_string(from)+"..."+std::to_string(to)+") to pool */\n";
    };
    return "\n/* Tail: add ValuA/B vgpr buffer"+interval(first,staging)+
        "\n/* Tail: add address/G2L vgpr"+interval(staging,end)+"\n";
}

inline ReductionTailTransition emit_ordinary_no_load(const ReductionSchedule& schedule) {
    const auto first=schedule.buffers.front().a.reg.first;
    const auto width_a=schedule.staging[0].reg.width;
    const auto width_b=schedule.staging[1].reg.width;
    const std::array tail_staging{BatchReadBinding{v(first,width_a),schedule.staging[0].alias},
                                 BatchReadBinding{v(first+width_a,width_b),schedule.staging[1].alias}};
    return emit_tail_staging_reset(emit_ordinary_no_load_finish(schedule,true),
        schedule.local_write,tail_staging,0xf01fff,release_reduction_buffers(schedule));
}

}
