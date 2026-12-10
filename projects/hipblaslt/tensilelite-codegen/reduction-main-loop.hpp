// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-writer.hpp"
#include "kernel-configuration.hpp"
#include "register-allocation.hpp"

namespace tensilelite::codegen {

struct ReductionOperandPairs {
    RegisterName a,b,b_high; // Two VGPRs per range.
};

struct ReductionMainLoopRegisters {
    std::array<BatchReadRegisters,2> reads; // A, B descriptor and offsets from batch setup.
    std::array<RegisterName,2> write_address,read_address,staging; // A, B LDS addresses and d16 staging.
    std::array<ReductionOperandPairs,2> operands; // X0, X1 pipeline buffers.
    RegisterName loop_counter,gsu,alpha,beta,m,n,k,tile_count_x,tile_count_y,mapped_x,mapped_y;
    Reg split_scratch,edge_scratch; // One SGPR and one SGPR pair.
    MfmaShape mfma{};
    MatrixOrder matrix_order=MatrixOrder::ba;
};

struct ReductionMainLoopLabels {
    std::string_view loop_begin,loop_end,to_pgr1,gsu_three,opt_nll_end,pgr1_end_opt_nll;
};

struct ReductionMainLoop {
    KernelAssembly main,ordinary_no_load; // A/B read increments and stagger wrap go between these.
};

namespace reduction_detail {

inline void wait_count(Writer& w,std::string_view counter,unsigned count,std::string comment) {
    const auto value=std::string(counter)+"("+std::to_string(count)+")";
    w.op(std::move(comment),"s_waitcnt",std::string_view(value));
}

inline void priority(Writer& w,unsigned level) {
    w.op("store optimization","s_setprio",level);
}

inline void pack_b(Writer& w,const ReductionOperandPairs& p) {
    // The d16_hi LDS reads already placed each high half in bits 16–31.
    for (unsigned i=0;i<2;++i) {
        const auto low=named(p.b,i,1,true);
        w.op("pack two half Vgpr to one Vgpr","v_or_b32",low,low,named(p.b_high,i,1,true));
    }
}

inline void mfma(Writer& w,const ReductionOperandPairs& p,AccumulatorRange acc,unsigned extra_range_zeros=2,
    MfmaShape shape={},MatrixOrder order=MatrixOrder::ba) {
    if (acc.width!=4 || acc.first%4 || acc.first>kPrototypeRegisterBound-acc.width)
        throw std::invalid_argument("reduction MFMA accumulator range");
    const auto first=std::to_string(acc.first),last=std::to_string(acc.first+acc.width-1);
    const auto dest="acc["+first+":"+last+"]";
    const auto lhs=order==MatrixOrder::ba ? p.b : p.a;
    const auto rhs=order==MatrixOrder::ba ? p.a : p.b;
    w.op("left value = acc["+first+"+0:"+last+"+0]",mfma_opcode(shape),
        std::string_view(dest),range(lhs,0,2,extra_range_zeros),range(rhs,0,2,extra_range_zeros),
        std::string_view(dest));
}

inline void local_read_operands(Writer& w,const ReductionOperandPairs& p,RegisterName read_a,RegisterName read_b,
    unsigned buffer,unsigned lds_bank,bool tail_markers=false) {
    if (buffer>1 || lds_bank>1) throw std::invalid_argument("K0 LDS pipeline buffer");
    // X1 reads A at the second MFMA step and B at the second padded K group.
    constexpr unsigned a_step=16,b_step=512,b_lane_bytes=64,b_padding_bytes=128;
    const auto desc=[&](unsigned step,unsigned i) {
        return "L -> Reg lro="+std::to_string(step*buffer)+
            " swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx="+std::to_string(i)+
            " oIdx=0 buffer="+std::to_string(buffer)+" iui=0 sync LDS"+std::to_string(lds_bank);
    };
    if (tail_markers) w.block("local read a");
    w.memory({2*a_step*buffer},desc(a_step,0),"ds_read_b64",range(p.a,0,2),named(read_a,0,1,true));
    if (tail_markers) w.block("local read b");
    for (unsigned i=0;i<4;++i) {
        const auto high=i%2!=0;
        w.memory({(2*b_step+b_padding_bytes)*buffer+i*b_lane_bytes},desc(b_step,i),
            high ? "ds_read_u16_d16_hi" : "ds_read_u16",
            named(high ? p.b_high : p.b,i/2,1,true),named(read_b,0,1,true));
    }
}

inline void writes_and_loads(Writer& w,const ReductionMainLoopRegisters& r,bool prefetch) {
    priority(w,3);
    constexpr std::array<unsigned,2> bytes_per_write{544,576};
    for (unsigned tensor=0;tensor<2;++tensor) {
        for (unsigned i=0;i<4;++i) {
            const auto index=std::to_string(i);
            const auto bytes=i*bytes_per_write[tensor];
            const auto layout=tensor==0 ? "(0*LSCA)*(MT0I+PAD) + ("+index+"*LSPA)"
                : "(0*LSCB) + ("+index+"*LSPB)(*MT1J+PAD)";
            const auto comment=std::string(tensor==0 ? "lwoA" : "lwoB")+"_0_0_"+index+"_0 = "+
                layout+" = "+std::to_string(bytes)+" sync LDS"+(prefetch ? "1" : "0");
            w.comment("sched write - iter 0 writesPerItem=1");
            wait_count(w,"vmcnt",prefetch ? 7 : 7-(tensor*4+i),"wait for global read before writing to local");
            w.memory({bytes},comment,i%2 ? "ds_write_b16_d16_hi" : "ds_write_b16",
                named(r.write_address[tensor],0,1,true),named(r.staging[tensor],d16_staging_index(i),1,true));
            if (prefetch) load_half(w,r.reads[tensor],r.staging[tensor],i);
        }
    }
}

inline void swap_buffers(Writer& w,const ReductionMainLoopRegisters& r) {
    const auto swap=[&](std::string_view access,const auto& addresses) {
        for (unsigned i=0;i<2;++i) {
            w.block("local "+std::string(access)+" swap offsets "+char('a'+i));
            const auto vgpr=named(addresses[i]);
            w.op("swap Red Blk","v_xor_b32",vgpr,hex(0x2000),vgpr);
        }
    };
    swap("write",r.write_address);
    swap("read",r.read_address);
    for (auto tensor:{"a","b"}) {
        w.block("local read init pointers "+std::string(tensor));
        w.block("localReadInitPointers");
    }
}

enum class IterationState { keep_prefetch, drain_pipeline };

inline void compute_iteration(Writer& w,const ReductionOperandPairs& p,AccumulatorRange acc,
    unsigned iteration,unsigned writes,unsigned reads,IterationState state=IterationState::keep_prefetch,
    MfmaShape shape={}, MatrixOrder order=MatrixOrder::ba) {
    auto text="wait for prior local read local write old=0, new="+std::to_string(writes+reads)+
        " newLW="+std::to_string(writes)+" newLR="+std::to_string(reads);
    if (iteration==0) text+=" for iteration == 0";
    wait_count(w,"lgkmcnt",writes+reads,std::move(text));
    w.comment("pack scheduling: packAIdx:0, packBIdx:2");
    pack_b(w,p);
    w.op("VALU packing writes to be consumed by matrix instruction","s_nop",1);
    mfma(w,p,acc,2,shape,order);
    const bool next_read=state==IterationState::keep_prefetch;
    if (next_read) priority(w,0);
    w.comment("numPrefetchIter="+std::to_string(next_read ? iteration : 0));
    for (const auto tensor:{"A","B"}) {
        const auto t=std::string(tensor);
        w.comment("dataAtIter"+t+"="+std::to_string(int(iteration)-1)+" numReadsIter"+t+"=1 skipReadsIter"+
            t+"="+(next_read ? "1" : "0")+" readsPerIter"+t+"="+(t=="A" ? "1" : "4"));
    }
}

inline void schedule_iteration(Writer& w,unsigned iteration,std::string_view note={}) {
    const auto index=std::to_string(iteration);
    w.comment("iter "+index+std::string(note));
    w.comment(" grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0 ");
    w.comment(" numMfmaForLR:0, syncPlrMfmaIndex:1 ");
    w.comment(" mfmaIndex:"+index+" ");
}

inline void steady_iteration(Writer& w,const ReductionMainLoopRegisters& r,AccumulatorRange acc,bool prefetch) {
    writes_and_loads(w,r,prefetch);
    swap_buffers(w,r);
    compute_iteration(w,r.operands[0],acc,0,8,5,IterationState::keep_prefetch,r.mfma,r.matrix_order);
    w.blank();
    schedule_iteration(w,1);
    wait_count(w,"lgkmcnt",0,"3wait for local write");
    w.assembly.sections.emplace_back(ReferenceComment{"Skip force waitcnt0",ReferenceCommentStyle::line});
    w.op(prefetch ? "PGR, and wait until LW done to sync" : "noLoadLoop sync","s_barrier");
    local_read_operands(w,r.operands[0],r.read_address[0],r.read_address[1],0,prefetch ? 1 : 0);
    compute_iteration(w,r.operands[1],acc,1,8,5,IterationState::keep_prefetch,r.mfma,r.matrix_order);
}

inline void finish_main_loop(Writer& w,const ReductionMainLoopRegisters& r,const ReductionMainLoopLabels& l) {
    w.blank();
    w.assembly.sections.emplace_back(ReferenceBanner{"Unrolled Loop - End"});
    w.block("closeLoop loopL finalLoop=1 tailLoop=0");
    const auto loop=named(r.loop_counter);
    w.op("dec counterL","s_sub_u32",loop,loop,1);
    w.op("counterL==2","s_cmp_eq_i32",loop,hex(2));
    w.op("restart LoopL","s_cbranch_scc0",l.loop_begin);
    w.label(l.loop_end);
    w.block("Before NLL: Check VGPR.checkin for INT8 LW");
    w.blank();
    w.assembly.sections.emplace_back(ReferenceBanner{"Ord. NoGlobalLoadLoop_1 - Begin"});
    w.blank();
    schedule_iteration(w,0,
        " (reset local read pointers iteration)  (swap and reset local write pointers iteration)"
        "  (swap local read pointers iteration) ");
    local_read_operands(w,r.operands[1],r.read_address[0],r.read_address[1],1,1);
    w.block("Global Read IncA");
    w.blank();
}

inline void optimized_no_load_guard(Writer& w,const ReductionMainLoopRegisters& r,const ReductionMainLoopLabels& l) {
    w.label(l.to_pgr1);
    w.op("Restore GSU","s_and_b32",r.split_scratch,named(r.gsu),hex(0xfff));
    w.op("GSU == 1 ?","s_cmp_eq_u32",r.split_scratch,1);
    w.op("branch if GSU != 1","s_cbranch_scc0",l.gsu_three);
    w.blank();
    w.assembly.sections.emplace_back(ReferenceBanner{"Opt. NoLoadLoop - Begin"});
    w.op("Beta == 0","s_cmpk_eq_u32",named(r.beta),0);
    w.op("Branch if Beta is not zero","s_cbranch_scc0",l.opt_nll_end);
    w.blank();
    w.op("Alpha == 1.0 ?","s_cmp_eq_u32",named(r.alpha),std::string_view("1.0"));
    w.op("branch if alpha != 1","s_cbranch_scc0",l.opt_nll_end);
    w.blank();
    const auto rem=r.edge_scratch.part(0),last=r.edge_scratch.part(1);
    const auto sgpr=[](Reg reg) {return "s"+std::to_string(reg.first);};
    const auto edge=[&](RegisterName size,RegisterName groups,RegisterName mapped,std::string_view axis,unsigned i) {
        const auto ordinal=std::to_string(i);
        w.block("Edge/NonEdge store path check ("+std::string(axis)+
            "): Size % 32 > 0 -> Edge store; else -> NonEdge store");
        w.op(sgpr(rem)+" = s["+std::string(size.name)+"] % 32","s_and_b32",rem,31,named(size));
        w.op("","s_add_u32",last,hex(-1),named(groups));
        w.op("wg"+ordinal+" >= nwg"+ordinal+(i==0 ? "-1 ?" : "-1"),"s_cmp_ge_u32",named(mapped),last);
        w.op("set rem","s_cselect_b32",rem,rem,0);
        w.op("rem > 0","s_cmpk_gt_u32",rem,0);
        w.op("jump if edges required","s_cbranch_scc1",l.opt_nll_end);
    };
    edge(r.m,r.tile_count_x,r.mapped_x,"M",0);
    edge(r.n,r.tile_count_y,r.mapped_y,"N (isSize1)",1);
    w.blank();
    w.op(sgpr(last)+" = s["+std::string(r.k.name)+"+0] % 32","s_and_b32",last,31,named(r.k,0,1,true));
    w.op("numIterL == 0","s_cmp_eq_u32",last,0);
    w.op("skip if tail loop required","s_cbranch_scc0",l.opt_nll_end);
}

inline void optimized_no_load(Writer& w,const ReductionMainLoopRegisters& r,const ReductionMainLoopLabels& l,
    AccumulatorRange acc) {
    optimized_no_load_guard(w,r,l);
    w.blank();
    schedule_iteration(w,0," (last unrolled loop)");
    local_read_operands(w,r.operands[1],r.read_address[0],r.read_address[1],1,0);
    priority(w,3);
    compute_iteration(w,r.operands[0],acc,0,0,5,IterationState::keep_prefetch,r.mfma,r.matrix_order);
    w.blank();
    schedule_iteration(w,1," (last unrolled loop)");
    compute_iteration(w,r.operands[1],acc,1,0,0,IterationState::drain_pipeline,r.mfma,r.matrix_order);
    w.label(l.pgr1_end_opt_nll);
}

inline void validate_main_loop(const ReductionMainLoopRegisters& r,const ReductionMainLoopLabels& l) {
    using batch_detail::shape;
    using batch_detail::no_overlap;
    const std::array scalar_live{r.loop_counter.range,r.gsu.range,r.alpha.range,r.beta.range,r.m.range,r.n.range,
        r.k.range,r.tile_count_x.range,r.tile_count_y.range,r.mapped_x.range,r.mapped_y.range};
    for (const auto reg:scalar_live) shape(reg,Bank::Scalar,1);
    shape(r.split_scratch,Bank::Scalar,1);
    shape(r.edge_scratch,Bank::Scalar,2);
    // The split check completes before the edge checks can reuse its scratch.
    no_overlap(std::array{r.split_scratch},scalar_live);
    no_overlap(std::array{r.edge_scratch},scalar_live);
    for (unsigned i=0;i<2;++i) {
        shape(r.write_address[i].range,Bank::Vector,1);
        shape(r.read_address[i].range,Bank::Vector,1);
        shape(r.staging[i].range,Bank::Vector,4);
        shape(r.reads[i].descriptor.range,Bank::Scalar,4,4);
        shape(r.reads[i].lane_offset.range,Bank::Vector,1);
        shape(r.reads[i].scalar_offsets.range,Bank::Scalar,3);
        for (auto p:{r.operands[i].a,r.operands[i].b,r.operands[i].b_high}) shape(p.range,Bank::Vector,2);
    }
    no_overlap(std::array{r.write_address[0].range,r.write_address[1].range,r.read_address[0].range,
        r.read_address[1].range,r.staging[0].range,r.staging[1].range,r.operands[0].a.range,
        r.operands[0].b.range,r.operands[0].b_high.range,r.operands[1].a.range,r.operands[1].b.range,
        r.operands[1].b_high.range},std::array{r.reads[0].lane_offset.range,r.reads[1].lane_offset.range});
    for (const auto label:{l.loop_begin,l.loop_end,l.to_pgr1,l.gsu_three,l.opt_nll_end,l.pgr1_end_opt_nll})
        if (label.empty()) throw std::invalid_argument("empty reduction main loop label");
}

} // namespace reduction_detail

inline ReductionMainLoop emit_reduction_main_loop(const ReductionMainLoopRegisters& r,const ReductionMainLoopLabels& l,
    AccumulatorRange accumulators) {
    using namespace reduction_detail;
    validate_main_loop(r,l);
    Writer main,no_load;
    steady_iteration(main,r,accumulators,true);
    finish_main_loop(main,r,l);
    steady_iteration(no_load,r,accumulators,false);
    optimized_no_load(no_load,r,l,accumulators);
    return {std::move(main.assembly),std::move(no_load.assembly)};
}

} // namespace tensilelite::codegen
