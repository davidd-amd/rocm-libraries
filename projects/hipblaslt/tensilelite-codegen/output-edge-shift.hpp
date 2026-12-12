// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "register-allocation.hpp"

#include <bit>

namespace tensilelite::codegen {

struct SingleWaveEdgeShiftInputs {
    BatchReadBinding workgroup;
    BatchReadOperand extent;
    BatchReadBinding serial;
    unsigned tile_width,read_width;
    AccumulatorRange accumulators;
};

struct SingleWaveEdgeShiftRegisters {
    Reg remaining,matrix_block,wave,read_block,component,permute_address,mask;
};

inline ReferenceProgram emit_single_wave_edge_shift(const SingleWaveEdgeShiftInputs& in,
                                                     const SingleWaveEdgeShiftRegisters& r) {
    using Op=BatchReadOperand;
    constexpr unsigned wave_width=64;
    if(!std::has_single_bit(in.tile_width) || in.tile_width>wave_width ||
       !std::has_single_bit(in.read_width) || in.read_width>in.tile_width ||
       in.accumulators.width==0 || in.accumulators.first>=kPrototypeRegisterBound ||
       in.accumulators.width>kPrototypeRegisterBound-in.accumulators.first ||
       r.mask.bank!=Bank::Scalar || r.mask.width!=2 || r.mask.first%2)
        throw std::invalid_argument("invalid single wave accumulator edge shift");
    const std::array vectors{r.remaining,r.matrix_block,r.wave,r.read_block,r.component,r.permute_address,in.serial.reg};
    for(std::size_t i=0;i<vectors.size();++i) {
        const auto reg=vectors[i];
        reg.validate();
        if(reg.bank!=Bank::Vector || reg.width!=1 || std::ranges::find(vectors.begin(),vectors.begin()+i,reg.first,&Reg::first)!=vectors.begin()+i)
            throw std::invalid_argument("single wave edge shift vector roles must be distinct dwords");
    }
    r.mask.validate();
    const auto* extent=std::get_if<Reg>(&in.extent.value);
    if(!extent) throw std::invalid_argument("accumulator edge shift needs a scalar extent");
    for(const auto reg:{in.workgroup.reg,*extent}) {
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=1 ||
           (reg.first>=r.mask.first && reg.first<r.mask.first+r.mask.width))
            throw std::invalid_argument("accumulator edge shift clobbers a scalar dimension");
    }
    ReferenceProgram out;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> ops,std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,ops,std::move(comment),std::move(before));
    };
    const auto hex=[](std::int64_t n){return Op{n,HexImmediate{}};};
    const auto name=[](Reg reg){return std::to_string(reg.first);};
    const auto label=[](unsigned remainder){return "label_ShiftVectorComponents1_GLVW"+std::to_string(remainder);};
    const auto header=[](std::string caption){return reference_banner(caption);};
    const auto done=label(0);
    const auto skip=[&]{emit("s_branch",{Op{done}},{},"\n/* no shifting */\n");};
    const auto mark=[&](std::string label,std::string before,std::string comment={}) {
        const auto column=label.size()+3;
        out.label(std::move(label),{.before=std::move(before),.comment=std::move(comment),.comment_column=column});
    };
    const Op vcc{"vcc"};
    const unsigned tile=in.tile_width, width=in.read_width;
    const unsigned tile_shift=std::countr_zero(tile), width_shift=std::countr_zero(width);
    const auto left=r.remaining, mb=r.matrix_block, wave=r.wave, block=r.read_block, component=r.component;
    constexpr std::string_view clipped="// wgMT = (wgMT < MT) ? wgMT : MT";
    constexpr const char* permute="// permute register between threads";

    emit("v_mov_b32",{left,in.workgroup.full()},{},"/* shift vector components d1 */\n");
    emit("v_mul_i32_i24",{left,hex(-std::int64_t(tile)),left},"// wg*MT");
    emit("v_add_co_u32",{left,vcc,in.extent,left},"// wgMT = Size - wg*MT");
    emit("v_mov_b32",{mb,hex(tile)},"// MT");
    emit("v_cmp_lt_u32",{r.mask,left,mb},"// wgMT < MT");
    emit("v_cndmask_b32",{left,mb,left,r.mask},std::string(clipped));
    emit("v_lshrrev_b32",{wave,std::countr_zero(wave_width),in.serial.full()},
         "// "+name(wave)+" = Serial / "+std::to_string(wave_width));
    emit("v_and_b32",{wave,0,wave},"// v"+name(wave)+" = v"+name(wave)+" % 1");
    emit("v_lshrrev_b32",{block,tile_shift,left},"// "+name(block)+" = "+name(left)+" / "+std::to_string(tile));
    emit("v_and_b32",{block,0,block},"// v"+name(block)+" = v"+name(block)+" % 1");
    emit("v_cmp_eq_u32",{r.mask,block,wave},"// wave_id == block_belong_to_wave?");
    emit("v_cndmask_b32",{left,mb,left,r.mask},std::string(clipped));

    emit("v_lshrrev_b32",{mb,tile_shift,left},"// "+name(mb)+" = "+name(left)+" / "+std::to_string(tile),
         "\n/* mbReg: which mb block need to shift, mb(matrixInstCoal("+std::to_string(tile)+") * VectorWidth(1)) */\n");
    emit("v_lshlrev_b32",{block,0,wave},"// v"+name(block)+" = v"+name(wave)+" * 1");
    emit("v_sub_u32",{mb,mb,block});
    emit("v_lshrrev_b32",{block,width_shift,left},"// "+name(block)+" = "+name(left)+" / "+std::to_string(width),
         "\n/* gbReg: glvw block id */\n");
    emit("v_lshrrev_b32",{component,0,in.serial.full()},"// "+name(component)+" = Serial / 1",
         "\n/* tgbReg: glvw block id */\n");
    emit("v_and_b32",{component,tile-1,component},
        "// v"+name(component)+" = v"+name(component)+" % "+std::to_string(tile));
    emit("v_lshrrev_b32",{component,width_shift,component},
        "// "+name(component)+" = "+name(component)+" / "+std::to_string(width),
        "                                                   // v"+name(component)+" = v"+name(component)+" * 1 (multiplier is 1, do nothing)\n");
    emit("v_lshlrev_b32",{wave,tile_shift-width_shift,wave},
         "// v"+name(wave)+" = v"+name(wave)+" * "+std::to_string(tile/width));
    emit("v_add_co_u32",{component,vcc,wave,component},"// tgbReg = (tid_coal * continOut) / GLVW");
    emit("v_sub_u32",{block,block,component});
    emit("v_and_b32",{wave,0,left},permute,"\n/* vwReg: glvw in which vw block? */\n");
    emit("v_lshrrev_b32",{wave,width_shift,wave},permute);
    emit("v_and_b32",{component,width-1,left},"// v"+name(component)+" = v"+name(left)+" % "+std::to_string(width),
         "\n/* rReg : reminder of M_size % GlobalReadVectorWidth */\n");

    for(unsigned remainder=1;remainder<width;++remainder) {
        const auto value=std::to_string(remainder);
        emit("v_cmp_eq_u32",{vcc,component,hex(remainder)},"// wgMT%VW == "+value);
        emit("s_cbranch_vccnz",{Op{label(remainder)}},"// branch to shift d1 r="+value);
    }
    skip();

    for(unsigned remainder=1;remainder<width;++remainder) {
        const auto value=std::to_string(remainder);
        const auto shift=label(remainder);
        mark(shift,"\n"+header("shift d1 r="+value));
        emit("v_cmp_eq_u32",{vcc,mb,hex(0)});
        emit("s_cbranch_vccnz",{Op{shift+"_BM0"}},{},"\n/* branch to shift d1 r"+value+" mb0 */\n");
    }
    for(unsigned remainder=1;remainder<width;++remainder) {
        const auto value=std::to_string(remainder);
        const auto shift=label(remainder)+"_BM0";
        mark(shift,"\n"+header("shift d1 r="+value+" mb=0"),"/// r"+value+" mb0");
        emit("v_cmp_eq_u32",{vcc,wave,hex(0)});
        emit("s_cbranch_vccnz",{Op{shift+"_VW0"}},{},"\n/* branch to shift d1 r"+value+" mb0 vw0 */\n");
    }

    for(unsigned remainder=1;remainder<width;++remainder) {
        const auto value=std::to_string(remainder);
        const auto spacing=remainder==1?"\n":"\n\n";
        mark(label(remainder)+"_BM0_VW0",spacing+header("shift d1 r="+value+" mb=0 vw0"),"/// r"+value+" mb0 vw0");
        emit("s_mov_b32",{r.mask.part(0),0});
        emit("v_cmpx_eq_u32",{r.mask,block,r.mask.part(0)},"// is thread in edge glvw region");
        emit("v_and_b32",{r.permute_address,wave_width-1,in.serial.full()},permute);
        emit("v_lshlrev_b32",{r.permute_address,2,r.permute_address},permute);
        for(unsigned element=0;element<in.accumulators.width;++element) {
            const Op acc{"acc"+std::to_string(in.accumulators.first+element)};
            emit("v_accvgpr_read_b32",{component,acc},"// glvw "+value+" mb 0 tt1 "+std::to_string(element)+" r 0");
            emit("s_nop",{1},"// v_accvgpr read vgpr after write vgpr: 2 wait states");
            const auto offset=4*(width-remainder);
            out.emit("ds_bpermute_b32",{component,r.permute_address,component},
                {.comment="// permute edge values",.instruction_modifier="offset:"+std::to_string(offset)});
            emit("s_waitcnt",{0},"// (Wait all)");
            emit("v_accvgpr_write_b32",{acc,component});
        }
        emit("s_mov_b64",{r.mask,{-1,HexImmediate{.unsigned_uppercase=true}}},"// to restore all threads active");
        emit("s_or_saveexec_b64",{vcc,r.mask},"// all threads active");
        skip();
    }
    mark(done,"\n","/// end shift0");
    out.trailer="\n";
    return out;
}

}
