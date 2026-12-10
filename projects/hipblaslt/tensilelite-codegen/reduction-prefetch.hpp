// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-writer.hpp"

namespace tensilelite::codegen {

struct ReductionPrefetchLabels {
    std::string_view shadow_init, last_iter, skip_long_branch;
    std::string_view skip_second_load, after_second_load;
    std::string_view open_loop, one_step, loop_end, loop_begin;
};

struct ReductionPrefetchRegisters {
    std::array<BatchReadRegisters,2> reads;
    std::array<RegisterName,2> local_write, local_read, staging;
    std::array<RegisterName,2> a_values, b_values, b_high;
    RegisterName full_steps;
    Reg branch_pc, branch_offset;
};

struct ReductionPrefetchLayout {
    std::array<unsigned,2> local_write_pitch;
    std::array<unsigned,2> second_read_base;
    unsigned b_read_pitch, buffer_select_bit;
};

struct ReductionPrefetch {
    KernelAssembly first_load, shadow_entry, staging;
    AccumulatorRange accumulators;
};

namespace reduction_detail {

inline void require_shape(Reg reg,Bank bank,unsigned width) {
    reg.validate();
    if (reg.bank!=bank || reg.width!=width)
        throw std::invalid_argument("reduction register shape");
}

inline void global_tile(Writer& w,const ReductionPrefetchRegisters& r) {
    for (unsigned input=0;input<r.reads.size();++input)
        for (unsigned element=0;element<4;++element)
            load_half(w,r.reads[input],r.staging[input],element);
}

inline void local_write_tile(Writer& w,const ReductionPrefetchRegisters& r,const ReductionPrefetchLayout& layout) {
    for (unsigned input=0;input<2;++input) {
        const char tensor=input==0 ? 'A':'B';
        w.block(input==0 ? "local write a":"local write b");
        for (unsigned i=0;i<4;++i) {
            const auto index=std::to_string(i);
            const auto offset=i*layout.local_write_pitch[input];
            const auto terms=input==0 ? "(0*LSCA)*(MT0I+PAD) + ("+index+"*LSPA)"
                                      : "(0*LSCB) + ("+index+"*LSPB)(*MT1J+PAD)";
            w.memory({offset},std::string("lwo")+tensor+"_0_0_"+index+"_0 = "+terms+
                " = "+std::to_string(offset)+" sync LDS0",i%2 ? "ds_write_b16_d16_hi":"ds_write_b16",
                named(r.local_write[input],0,1,true),named(r.staging[input],d16_staging_index(i),1,true));
        }
    }
}

inline void local_prefetch(Writer& w,const ReductionPrefetchRegisters& r,
    const ReductionPrefetchLayout& layout,unsigned phase) {
    const auto note=[phase](unsigned lane) {
        return "L -> Reg lro="+std::to_string(lane==0 ? phase*16:phase*512);
    };
    const auto comment=[phase,&note](unsigned input,unsigned lane) {
        return note(input)+" swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx="+std::to_string(lane)+
            " oIdx=0 buffer="+std::to_string(phase)+" iui=0 sync LDS0";
    };
    const auto base_a=phase ? layout.second_read_base[0]:0;
    const auto base_b=phase ? layout.second_read_base[1]:0;
    w.memory({base_a},comment(0,0),"ds_read_b64",range(r.a_values[phase],0,2),
        named(r.local_read[0],0,1,true));
    if (!phase) w.block("local read prefetch b");
    for (unsigned i=0;i<4;++i)
        w.memory({base_b+i*layout.b_read_pitch},comment(1,i),i%2 ? "ds_read_u16_d16_hi":"ds_read_u16",
            named(i%2 ? r.b_high[phase]:r.b_values[phase],i/2,1,true),named(r.local_read[1],0,1,true));
}

inline void render_prefetch_pool_release(Writer& w,const ReductionPrefetchRegisters& r,
    AccumulatorRange accum) {
    const auto acc_end=accum.first+accum.width;
    const auto value_begin=r.a_values[0].range.first;
    const auto value_end=r.b_high[1].range.first+r.b_high[1].range.width;
    w.comment("initC: remove ValuC vgpr buffer [0...0) from pool");
    w.blank();
    w.comment("initC: remove acc vgpr buffer ["+std::to_string(accum.first)+"..."+
        std::to_string(acc_end)+") from pool");
    w.blank();
    w.comment("initC: remove ValuA/B vgpr buffer ["+std::to_string(value_begin)+"..."+
        std::to_string(value_end)+") from pool");
}

} // namespace reduction_detail

inline ReductionPrefetch emit_reduction_prefetch(const ReductionPrefetchRegisters& r,
    const ReductionPrefetchLabels& labels,const ReductionPrefetchLayout& layout,AccumulatorRange accum) {
    using namespace reduction_detail;
    if (accum.width!=4 || accum.first>kPrototypeRegisterBound-accum.width)
        throw std::invalid_argument("gfx950 prefetch accumulator range");
    for (unsigned input=0;input<2;++input) {
        const auto& read=r.reads[input];
        require_shape(read.descriptor.range,Bank::Scalar,4);
        require_shape(read.lane_offset.range,Bank::Vector,1);
        require_shape(read.scalar_offsets.range,Bank::Scalar,3);
        require_shape(r.local_write[input].range,Bank::Vector,1);
        require_shape(r.local_read[input].range,Bank::Vector,1);
        require_shape(r.staging[input].range,Bank::Vector,4);
        require_shape(r.a_values[input].range,Bank::Vector,2);
        require_shape(r.b_values[input].range,Bank::Vector,2);
        require_shape(r.b_high[input].range,Bank::Vector,2);
    }
    require_shape(r.full_steps.range,Bank::Scalar,1);
    require_shape(r.branch_pc,Bank::Scalar,2);
    require_shape(r.branch_offset,Bank::Scalar,1);

    Writer first,shadow,staged;
    first.comment("local read addresses: init pointers a");
    first.block("localReadInitPointers");
    first.comment("local read addresses: init pointers b");
    first.block("localReadInitPointers");
    first.block("prefetch: global -> local");
    first.op("at last iteration?","s_cmp_eq_u32",named(r.full_steps),0);
    first.op("optimization store","s_setprio",0);
    first.op("skip to ShadowInitStart iter b/c numIter==0","s_cbranch_scc1",labels.shadow_init);
    global_tile(first,r);
    first.blank();

    shadow.label(labels.shadow_init);
    shadow.op("alpha >= numSgprPreload, wait for kern args before","s_nop",1);

    render_prefetch_pool_release(staged,r,accum);
    for (unsigned i=0;i<accum.width;++i)
        staged.op("initC","v_accvgpr_write","acc"+std::to_string(accum.first+i),0);
    const auto count=named(r.full_steps);
    staged.op("at last iteration?","s_cmp_eq_u32",count,0);
    staged.block("after InitC, skip to end of prefetch last iter if numIter==0");
    staged.block(std::string(labels.last_iter));
    staged.op("Only branch on scc1","s_cbranch_scc0",labels.skip_long_branch);
    staged.op("addr of next instr","s_getpc_b64",r.branch_pc);
    staged.op("target branch offset","s_add_i32",r.branch_offset,labels.last_iter,4);
    staged.op("add target branch offset","s_add_u32",r.branch_pc.part(0),r.branch_pc.part(0),r.branch_offset);
    staged.op("add high and carry","s_addc_u32",r.branch_pc.part(1),r.branch_pc.part(1),0);
    staged.op("branch to "+std::string(labels.last_iter),"s_setpc_b64",r.branch_pc);
    staged.label(labels.skip_long_branch);
    staged.op("wait for global read","s_waitcnt","vmcnt(0)");

    local_write_tile(staged,r,layout);
    for (unsigned input=0;input<2;++input) {
        staged.block(input==0 ? "local write swap a":"local write swap b");
        const auto address=named(r.local_write[input]);
        staged.op("swap Red Blk","v_xor_b32",address,hex(layout.buffer_select_bit),address);
    }
    staged.op("PGR=2 but only 1 loop","s_cmp_eq_u32",count,hex(1));
    staged.op("PGR=2 but only 1 loop","s_cbranch_scc1",labels.skip_second_load);
    global_tile(staged,r);
    staged.op("jump to PGR=2 label","s_branch",labels.after_second_load);
    staged.label(labels.skip_second_load);
    staged.label(labels.after_second_load);
    staged.op("0prefetch wait for local write","s_waitcnt","lgkmcnt(0)");
    staged.assembly.sections.emplace_back(ReferenceComment{"Skip force waitcnt0",ReferenceCommentStyle::line});
    staged.op("LW to PLR, sync","s_barrier");
    staged.block("local read prefetch a");
    local_prefetch(staged,r,layout,0);
    for (unsigned input=0;input<2;++input) {
        staged.block(input==0 ? "local read inc a":"local read inc b");
        staged.comment(input==0 ? "N/A, lro->16":"N/A, lro->512");
        staged.comment("localReadDoCntA 1 localReadDoCntMXSA 0 localReadDoCntB 1 localReadDoCntMXSB 0 localReadDoCntM 0");
    }
    staged.blank();
    staged.assembly.sections.emplace_back(ReferenceBanner{"Unrolled Loop(s) - Begin"});
    staged.label(labels.open_loop);
    staged.op("LoopCounterL == 1 (PGR>=2, not Suppress: single-loop -> toPGR1)","s_cmp_eq_u32",count,hex(1));
    staged.op("PGR=2 but only 1 loop, toPGR1","s_cbranch_scc1",labels.one_step);
    staged.op("LoopCounterL < EndCounter","s_cmp_le_u32",count,hex(2));
    staged.op("do not enter LoopL","s_cbranch_scc1",labels.loop_end);
    staged.assembly.sections.emplace_back(ReferenceAlignment{16});
    staged.label(labels.loop_begin);
    staged.blank();
    staged.assembly.sections.emplace_back(ReferenceBanner{"Unrolled Loop 1/1 - Begin"});
    staged.block("Begin Each Unroll: Check VGPR.checkin for INT8 LW");
    staged.block("iter 0 (reset local read pointers iteration)  (swap and reset local write pointers iteration)  (swap local read pointers iteration) ");
    staged.comment(" grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0 ");
    staged.comment(" numMfmaForLR:0, syncPlrMfmaIndex:1 ");
    staged.comment(" mfmaIndex:0 ");
    local_prefetch(staged,r,layout,1);
    staged.blank();

    return {std::move(first.assembly),std::move(shadow.assembly),std::move(staged.assembly),accum};
}

} // namespace tensilelite::codegen
