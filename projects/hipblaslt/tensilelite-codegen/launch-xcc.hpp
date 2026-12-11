// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-division.hpp"

namespace tensilelite::codegen {

struct XccInputs {
    BatchReadBinding flattened, packed_wgm;
    Reg total_workgroups;
};

struct XccRegisters {
    Reg temp0, temp1, temp2, log_xcc, cu_count, division_scratch;
};

struct XccLabels {
    std::string skip="label_skip_WGMXCC", cu_group="label_XCCG_nonzero";
};

struct XccRedistribution {
    ReferenceProgram instructions;
    Reg flattened;
};

inline XccRedistribution emit_xcc_redistribution(const XccInputs& inputs,const XccRegisters& registers,
                                                const XccLabels& labels={}) {
    const std::array live{inputs.flattened.reg,inputs.packed_wgm.reg,inputs.total_workgroups,
                          registers.temp0,registers.temp1,registers.temp2,registers.log_xcc,registers.cu_count};
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=1)
            throw std::invalid_argument("XCC redistribution requires scalar register roles");
        for(std::size_t j=0;j<i;++j)
            if(reg.first==live[j].first)
                throw std::invalid_argument("XCC redistribution scalar roles overlap");
    }
    if(labels.skip.empty() || labels.cu_group.empty() || labels.skip==labels.cu_group)
        throw std::invalid_argument("XCC redistribution branch labels must be distinct");

    using Op=BatchReadOperand;
    XccRedistribution result{{},inputs.flattened.reg};
    auto& p=result.instructions;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(p,opcode,operands,std::move(comment),std::move(before));
    };
    const auto fmt=[](Reg reg) { std::ostringstream text; text<<reg; return text.str(); };
    const auto flat=inputs.flattened.full(),wgm=inputs.packed_wgm.full();
    const auto total=inputs.total_workgroups;
    const auto t0=registers.temp0,t1=registers.temp1,t2=registers.temp2;
    const auto log=registers.log_xcc,cu=registers.cu_count;
    const Op skip{labels.skip},cu_group{labels.cu_group};
    emit("s_lshr_b32",{log,wgm,Op{16,HexImmediate{}}},"// Get WGMXCC","/* remap workgroup to XCCs */\n");
    emit("s_ff1_i32_b32",{log,log},"// Get log(WGMXCC)");
    emit("s_lshr_b32",{cu,wgm,Op{22,HexImmediate{}}},"// Get CU_Count");
    emit("s_cmp_gt_i32",{log,0},{},"/* remap WGs if WGMXCC > 1 ( log(WGMXCC) > 0 ) */\n");
    emit("s_cbranch_scc0",{skip});
    emit("s_lshr_b32",{t0,total,log},{},"/* only remap WGs in the range */\n");
    emit("s_lshl_b32",{t0,t0,log});
    emit("s_cmp_ge_u32",{flat,t0});
    emit("s_cbranch_scc1",{skip});
    emit("s_cmp_eq_u32",{cu,0},"// CU_Count == 0 ?");
    emit("s_cbranch_scc0",{cu_group});
    emit("s_lshr_b32",{t0,flat,log});
    emit("s_bfm_b32",{t1,log,0});
    emit("s_and_b32",{t1,flat,t1});
    emit("s_lshr_b32",{t2,total,log});
    emit("s_mul_i32",{t1,t1,t2});
    emit("s_add_u32",{flat,t0,t1});
    emit("s_branch",{skip});

    p.label(labels.cu_group);
    emit_launch_divide_f64(p,flat,cu,t0,t1,registers.division_scratch,
        "// "+fmt(t0)+" = s["+std::string(inputs.flattened.alias)+"] / "+fmt(cu),
        "/* temp0 = (wg//CU_Count)*CU_Count */\n");
    emit("s_mul_i32",{t0,t0,cu});
    emit("s_lshr_b32",{t1,t1,log},{},"/* temp1 = (wg%CU_Count)//WGMXCC */\n");
    emit("s_add_u32",{t0,t0,t1},{},"/* temp0 = temp0 + temp1 */\n");
    emit_launch_divide_f64(p,total,cu,t1,std::nullopt,registers.division_scratch,
        "// "+fmt(t1)+" = "+fmt(total)+" / "+fmt(cu),
        "/* temp1 = (wg%WGMXCC) * ((WGs - (WGs//CU_Count) * CU_Count) if (wg > (WGs//CU_Count) * CU_Count) else CU_Count)//WGMXCC */\n");
    emit("s_mul_i32",{t1,t1,cu});
    emit("s_sub_u32",{t2,total,t1});
    emit("s_cmp_gt_u32",{flat,t1});
    emit("s_cselect_b32",{t1,t2,cu});
    emit("s_lshr_b32",{t1,t1,log});
    emit("s_bfm_b32",{t2,log,0});
    emit("s_and_b32",{t2,flat,t2});
    emit("s_mul_i32",{t1,t1,t2});
    emit("s_add_u32",{flat,t0,t1},{},"/* WorkGroup0 = temp0 + temp1 */\n");
    p.label(labels.skip,{.comment="/// skip WGMXCC if no enough WGs to remap",
                         .comment_column=labels.skip.size()+3});
    return result;
}

}
