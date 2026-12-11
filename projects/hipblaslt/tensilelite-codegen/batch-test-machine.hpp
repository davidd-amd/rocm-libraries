// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "kernel.hpp"

#include <bit>
#include <cassert>
#include <limits>
#include <map>

struct Machine {
    std::array<std::uint32_t,128> regs{};
    std::map<std::uint64_t,std::uint64_t> memory;
    bool carry=false;
    unsigned loads=0;
    bool alpha_is_zero=false;
    std::uint64_t pair(tensilelite::codegen::Reg r) const { return regs.at(r.first)|(std::uint64_t(regs.at(r.first+1))<<32); }
    void pair(tensilelite::codegen::Reg r,std::uint64_t x) { regs.at(r.first)=x; regs.at(r.first+1)=x>>32; }
    std::uint32_t read(const tensilelite::codegen::Operand& x) const {
        if(const auto* r=std::get_if<tensilelite::codegen::Reg>(&x)) return regs.at(r->first);
        return std::uint32_t(std::get<std::int64_t>(x));
    }
    void run(const tensilelite::codegen::Sequence& program,bool stop_before_vector=false) {
        namespace cg=tensilelite::codegen;
        const auto& nodes=program.nodes();
        for(auto cursor=nodes.begin();cursor!=nodes.end();++cursor) {
            if(std::holds_alternative<cg::Label>(*cursor)) continue;
            const auto& instruction=std::get<cg::Instruction>(*cursor);
            const auto& a=instruction.operands;
            const auto& op=instruction.opcode;
            if(stop_before_vector && op.starts_with("v_")) return;
            if(op=="s_waitcnt" || op=="s_setprio") continue;
            if(op=="s_cmp_eq_u32" || op=="s_cmp_ge_u32" || op=="s_cmp_ge_i32") {
                const auto left=read(a.at(0)),right=read(a.at(1));
                if(op=="s_cmp_eq_u32") carry=left==right;
                else if(op=="s_cmp_ge_u32") carry=left>=right;
                else carry=std::bit_cast<std::int32_t>(left)>=std::bit_cast<std::int32_t>(right);
                continue;
            }
            if(op=="v_cmp_eq_f32") {
                assert(std::get<std::string>(a.at(2))=="0.0");
                alpha_is_zero=std::bit_cast<float>(read(a.at(1)))==0.0f;
                continue;
            }
            if(op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1" || op=="s_cbranch_vccz") {
                const auto branch=op=="s_branch" || (op=="s_cbranch_scc0" && !carry) ||
                    (op=="s_cbranch_scc1" && carry) || (op=="s_cbranch_vccz" && !alpha_is_zero);
                if(branch) {
                    const auto& target=std::get<std::string>(a.at(0));
                    cursor=std::find_if(nodes.begin(),nodes.end(),[&](const auto& node) {
                        const auto* label=std::get_if<cg::Label>(&node);
                        return label && label->name==target;
                    });
                    if(cursor==nodes.end()) throw std::logic_error("unknown batch test branch target");
                }
                continue;
            }
            const auto dest=std::get<cg::Reg>(a.at(0));
            if(op=="s_mov_b32") regs.at(dest.first)=read(a.at(1));
            else if(op=="s_mov_b64") {
                if(const auto* reg=std::get_if<cg::Reg>(&a.at(1))) pair(dest,pair(*reg));
                else pair(dest,std::get<std::int64_t>(a.at(1)));
            } else if(op=="s_and_b32" || op=="s_xor_b32") {
                const auto left=read(a.at(1)),right=read(a.at(2));
                regs.at(dest.first)=op=="s_and_b32"?(left&right):(left^right);
                carry=regs.at(dest.first)!=0;
            } else if(op=="s_lshl_b32" || op=="s_lshr_b32") {
                const auto value=read(a.at(1)),shift=read(a.at(2))&31u;
                regs.at(dest.first)=op=="s_lshl_b32"?value<<shift:value>>shift;
                carry=regs.at(dest.first)!=0;
            } else if(op=="s_sub_i32") {
                const auto left=std::bit_cast<std::int32_t>(read(a.at(1)));
                const auto right=std::bit_cast<std::int32_t>(read(a.at(2)));
                const auto difference=std::int64_t(left)-right;
                regs.at(dest.first)=std::uint32_t(difference);
                carry=difference<std::numeric_limits<std::int32_t>::min() ||
                      difference>std::numeric_limits<std::int32_t>::max();
            } else if(op=="s_abs_i32") {
                const auto value=std::bit_cast<std::int32_t>(read(a.at(1)));
                regs.at(dest.first)=value<0?std::uint32_t(-std::int64_t(value)):std::uint32_t(value);
                carry=regs.at(dest.first)!=0;
            } else if(op=="s_cselect_b32") {
                regs.at(dest.first)=read(a.at(carry?1:2));
            } else if(op=="s_sub_u32" || op=="s_subb_u32") {
                const auto left=std::uint64_t(read(a.at(1)));
                const auto right=std::uint64_t(read(a.at(2)))+(op=="s_subb_u32" && carry);
                regs.at(dest.first)=left-right;
                carry=left<right;
            } else if(op=="s_lshl_b64") pair(dest,pair(std::get<tensilelite::codegen::Reg>(a.at(1)))<<read(a.at(2)));
            else if(op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(read(a.at(1)))+read(a.at(2))+(op=="s_addc_u32"?carry:0);
                regs.at(dest.first)=sum; carry=sum>>32;
            } else if(op=="s_mul_i32" || op=="s_mul_hi_u32") {
                const auto product=std::uint64_t(read(a.at(1)))*read(a.at(2));
                regs.at(dest.first)=op=="s_mul_hi_u32"?product>>32:product;
            } else if(op=="s_load_dwordx2") {
                pair(dest,memory.at(pair(std::get<tensilelite::codegen::Reg>(a.at(1)))+read(a.at(2)))); ++loads;
            } else throw std::logic_error("unsupported batch test instruction");
        }
    }
};
