// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-prefetch.hpp"
#include "reduction-schedule.hpp"

namespace tensilelite::codegen {

struct ReductionMainInputs {
    BatchReadBinding loop_count;
    Reg far_branch_pc,far_branch_offset;
    unsigned lds_swap_bytes=0x2000;
    std::string_view prefetch_end="label_PrefetchGlobalLastIterEnd";
    std::string_view begin="label_LoopBeginL",end="label_LoopEndL",single="label_toPGR1";
    unsigned workgroup_size=256;
    bool store_priority=true;
};

struct ReductionTransfers {
    std::variant<std::array<PrefetchTensor,2>,std::array<VectorPrefetchTensor,2>> tensors;

    void validate() const {
        if(const auto* vector=std::get_if<1>(&tensors))
            for(const auto& tensor:*vector) tensor.validate();
    }

    unsigned accesses(unsigned side) const {
        const auto* vector=std::get_if<1>(&tensors);
        return vector ? vector->at(side).vector_offsets.reg.width : std::get<0>(tensors).at(side).staging.reg.width;
    }

    void load(ReferenceProgram& out,unsigned side,unsigned access) const {
        if(const auto* vector=std::get_if<1>(&tensors))
            emit_vector_prefetch_access(out,vector->at(side),access);
        else
            emit_prefetch_access(out,std::get<0>(tensors).at(side),access);
    }

    void write(ReferenceProgram& out,const ReductionSchedule& schedule,
               unsigned side,unsigned access,unsigned bank,std::string before={}) const {
        if(const auto* vector=std::get_if<1>(&tensors))
            emit_vector_lds_write(out,vector->at(side),side,access,bank,std::move(before));
        else
            emit_reduction_write(out,schedule,side,access,bank,std::move(before));
    }
};

inline std::string reduction_lds_wait(unsigned pending) {
    constexpr unsigned gfx950_max_lgkmcnt=15;
    return "lgkmcnt("+std::to_string(std::min(pending,gfx950_max_lgkmcnt))+")";
}

inline void emit_reduction_swap(ReferenceProgram& program,const BatchReadBinding& address,
                                unsigned swap_bytes,std::string before) {
    const auto reg=address.full();
    program.emit("v_xor_b32",{reg.value,std::int64_t(swap_bytes),reg.value},{
        .before=std::move(before),.comment="// swap Red Blk",.operands={reg.display,HexImmediate{},reg.display}});
}

inline std::string reduction_iteration_note(unsigned iteration) {
    const auto step=std::to_string(iteration);
    return "\n/* iter "+step+
        (iteration==0?" (reset local read pointers iteration)  (swap and reset local write pointers iteration)"
                       "  (swap local read pointers iteration)  ":" ")+"*/\n"
        "/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */\n"
        "/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */\n"
        "/*  mfmaIndex:"+step+"  */\n";
}

inline std::string reduction_iteration_result(unsigned iteration) {
    const auto reads=[&](char side,unsigned per_iter) {
        return std::string("/* dataAtIter")+side+'='+std::to_string(int(iteration)-1)+
               " numReadsIter"+side+"=1 skipReadsIter"+side+"=1 readsPerIter"+side+'='+
               std::to_string(per_iter)+" */\n";
    };
    return "/* numPrefetchIter="+std::to_string(iteration)+" */\n"+reads('A',1)+reads('B',4);
}

inline ReferenceProgram emit_reduction_main_prep(const ReductionSchedule& schedule,
    const ReductionTransfers& transfers,const ReductionMainInputs& in) {
    using Op=BatchReadOperand;
    transfers.validate();
    if(schedule.accumulators.width!=4 || schedule.accumulators.first>kPrototypeRegisterBound-4)
        throw std::invalid_argument("main reduction expects four accumulators");
    validate_guard_scalar(in.loop_count.reg);
    validate_guard_scalar(in.far_branch_offset);
    in.far_branch_pc.validate();
    if(in.far_branch_pc.bank!=Bank::Scalar || in.far_branch_pc.width!=2 || in.far_branch_pc.first%2)
        throw std::invalid_argument("main reduction far branch address");
    ReferenceProgram out;
    const auto accumulators=schedule.accumulators;
    const auto first_input=schedule.buffers.front().a.reg.first;
    const auto last_input=schedule.buffers.back().b_high.reg;
    const auto removed_range=[](std::string_view name,unsigned first,unsigned end) {
        return "/* initC: remove "+std::string(name)+" vgpr buffer ["+std::to_string(first)+"..."+
            std::to_string(end)+") from pool */\n";
    };
    for(unsigned acc=0;acc<accumulators.width;++acc) {
        const auto prefix=acc==0?removed_range("ValuC",0,0)+"\n"+
            removed_range("acc",accumulators.first,accumulators.first+accumulators.width)+"\n"+
            removed_range("ValuA/B",first_input,last_input.first+last_input.width):std::string{};
        out.emit("v_accvgpr_write",{"acc"+std::to_string(accumulators.first+acc),std::int64_t(0)},
                 {.before=prefix,.comment="// initC"});
    }
    const auto loop=in.loop_count.full();
    const auto addr=in.far_branch_pc;
    const auto offset=in.far_branch_offset;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(comment),std::move(before));
    };
    emit("s_cmp_eq_u32",{loop,0},"// at last iteration?");
    emit("s_cbranch_scc0",{Op{"label_NoBranch_0"}},"// Only branch on scc1",
        "\n/* after InitC, skip to end of prefetch last iter if numIter==0 */\n\n/* "+
        std::string(in.prefetch_end)+" */\n");
    emit("s_getpc_b64",{addr},"// addr of next instr");
    emit("s_add_i32",{offset,Op{in.prefetch_end},4},"// target branch offset");
    emit("s_add_u32",{addr.part(0),addr.part(0),offset},"// add target branch offset");
    emit("s_addc_u32",{addr.part(1),addr.part(1),0},"// add high and carry");
    emit("s_setpc_b64",{addr},"// branch to "+std::string(in.prefetch_end));
    out.label("label_NoBranch_0");
    emit("s_waitcnt",{Op{"vmcnt(0)"}},"// wait for global read");
    for(unsigned tensor=0;tensor<2;++tensor)
        for(unsigned access=0;access<transfers.accesses(tensor);++access)
            transfers.write(out,schedule,tensor,access,0,access==0?
                "\n/* local write "+std::string(1,char('a'+tensor))+" */\n":std::string{});
    for(unsigned tensor=0;tensor<2;++tensor)
        emit_reduction_swap(out,schedule.local_write[tensor],in.lds_swap_bytes,
                            "\n/* local write swap "+std::string(1,char('a'+tensor))+" */\n");
    const Op one{1,HexImmediate{}},two{2,HexImmediate{}};
    emit("s_cmp_eq_u32",{loop,one},"// PGR=2 but only 1 loop");
    emit("s_cbranch_scc1",{Op{"label_skipPGR2_1"}},"// PGR=2 but only 1 loop");
    for(unsigned tensor=0;tensor<2;++tensor)
        for(unsigned access=0;access<transfers.accesses(tensor);++access) transfers.load(out,tensor,access);
    emit("s_branch",{Op{"label_skipPGR2_2"}},"// jump to PGR=2 label");
    out.label("label_skipPGR2_1");
    out.label("label_skipPGR2_2");
    emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// 0prefetch wait for local write");
    const bool wave_local=in.workgroup_size==64;
    if(!wave_local) out.emit("s_barrier",{},{.before="// Skip force waitcnt0\n",.comment="// LW to PLR, sync"});
    emit_reduction_reads(out,schedule,0,0,
        std::string(wave_local?"// Skip barrier: NumThreads=64LW to PLR, sync\n":"")+"\n/* local read prefetch a */\n",
        "\n/* local read prefetch b */\n");
    std::string init_reader;
    for(unsigned tensor=0;tensor<2;++tensor)
        init_reader+="\n/* local read inc "+std::string(1,char('a'+tensor))+" */\n/* N/A, lro->"+
            std::to_string(schedule.geometry.read_buffer_elements[tensor])+
            " */\n/* localReadDoCntA 1 localReadDoCntMXSA 0 localReadDoCntB 1 localReadDoCntMXSB 0 localReadDoCntM 0 */\n";
    out.label("label_openLoopL",{.before=init_reader+"\n"+reference_banner("Unrolled Loop(s) - Begin")});
    emit("s_cmp_eq_u32",{loop,one},"// LoopCounterL == 1 (PGR>=2, not Suppress: single-loop -> toPGR1)");
    emit("s_cbranch_scc1",{Op{in.single}},"// PGR=2 but only 1 loop, toPGR1");
    emit("s_cmp_le_u32",{loop,two},"// LoopCounterL < EndCounter");
    emit("s_cbranch_scc1",{Op{in.end}},"// do not enter LoopL");
    out.label(std::string(in.begin),{.before=".align 16\n"});
    emit_reduction_reads(out,schedule,1,0,"\n"+reference_banner("Unrolled Loop 1/1 - Begin")+
        "\n/* Begin Each Unroll: Check VGPR.checkin for INT8 LW */\n"+reduction_iteration_note(0));
    out.trailer="\n";
    return out;
}

inline ReferenceProgram emit_reduction_main_schedule(const ReductionSchedule& schedule,
    const ReductionTransfers& transfers,const ReductionMainInputs& in) {
    transfers.validate();
    ReferenceProgram out;
    const auto priority=[&](unsigned level) {
        if(in.store_priority)
            out.emit("s_setprio",{std::int64_t(level)},{.comment="// store optimization"});
    };
    priority(3);
    constexpr unsigned local_reads=5;
    const auto local_writes=transfers.accesses(0)+transfers.accesses(1);
    const auto wait_global="vmcnt("+std::to_string(local_writes-1)+")";
    for(unsigned tensor=0;tensor<2;++tensor) {
        for(unsigned access=0;access<transfers.accesses(tensor);++access) {
            out.emit("s_waitcnt",{wait_global},{.before="/* sched write - iter 0 writesPerItem=1 */\n",
                .comment="// wait for global read before writing to local"});
            transfers.write(out,schedule,tensor,access,1);
            transfers.load(out,tensor,access);
        }
    }
    for(bool write:{true,false})
        for(unsigned tensor=0;tensor<2;++tensor)
            emit_reduction_swap(out,write?schedule.local_write[tensor]:schedule.local_read[tensor],
                in.lds_swap_bytes,"\n/* local "+std::string(write?"write":"read")+" swap offsets "+
                std::string(1,char('a'+tensor))+" */\n");
    const auto local_pending=std::to_string(local_writes+local_reads);
    const auto wave_wait=reduction_lds_wait(local_writes+local_reads);
    const auto wave_comment="// wait for prior local read local write old=0, new="+local_pending+
        " newLW="+std::to_string(local_writes)+" newLR="+std::to_string(local_reads);
    out.emit("s_waitcnt",{wave_wait},{
        .before="\n/* local read init pointers a */\n\n/* localReadInitPointers */\n"
                "\n/* local read init pointers b */\n\n/* localReadInitPointers */\n",
        .comment=wave_comment+" for iteration == 0"});
    emit_reduction_mfma(out,schedule,0);
    priority(0);
    out.emit("s_waitcnt",{std::string("lgkmcnt(0)")},{
        .before=reduction_iteration_result(0)+reduction_iteration_note(1),
        .comment="// 3wait for local write"});
    const bool wave_local=in.workgroup_size==64;
    if(!wave_local) out.emit("s_barrier",{},{.before="// Skip force waitcnt0\n",
        .comment="// PGR, and wait until LW done to sync"});
    emit_reduction_reads(out,schedule,0,1,
        wave_local?"// Skip barrier: NumThreads=64PGR, and wait until LW done to sync\n":"");
    out.emit("s_waitcnt",{wave_wait},{.comment=wave_comment});
    emit_reduction_mfma(out,schedule,1);
    priority(0);
    const auto loop=in.loop_count.full();
    out.emit("s_sub_u32",{loop.value,loop.value,std::int64_t(1)},{
        .before=reduction_iteration_result(1)+"\n"+reference_banner("Unrolled Loop - End")+
            "\n/* closeLoop loopL finalLoop=1 tailLoop=0 */\n",
        .comment="// dec counterL",.operands={loop.display,loop.display}});
    out.emit("s_cmp_eq_i32",{loop.value,std::int64_t(2)},{.comment="// counterL==2",
        .operands={loop.display,HexImmediate{}}});
    out.emit("s_cbranch_scc0",{std::string(in.begin)},{.comment="// restart LoopL"});
    out.label(std::string(in.end));
    emit_reduction_reads(out,schedule,1,1,"\n/* Before NLL: Check VGPR.checkin for INT8 LW */\n\n"+
        reference_banner("Ord. NoGlobalLoadLoop_1 - Begin")+reduction_iteration_note(0));
    out.trailer="\n/* Global Read IncA */\n\n";
    return out;
}

}
