// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <bit>
#include <cassert>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>

struct Machine {
    std::array<std::uint32_t,tensilelite::codegen::kPrototypeRegisterBound> regs{},vector_regs{};
    std::array<std::uint32_t,tensilelite::codegen::kPrototypeRegisterBound> accumulator_regs{};
    std::map<std::uint64_t,std::uint64_t> memory;
    std::map<std::uint32_t,std::uint32_t> lds;
    std::vector<std::pair<std::uint64_t,std::uint32_t>> stores;
    std::vector<std::pair<std::uint64_t,std::uint32_t>> buffer_reads;
    bool verify_buffer_waits=false;
    bool carry=false;
    unsigned loads=0;
    bool alpha_is_zero=false;
    // The launch tests model lane zero and whether it participates in EXEC.
    bool exec_active=true;
    std::uint64_t pair(tensilelite::codegen::Reg r) const {
        const auto& bank=r.bank==tensilelite::codegen::Bank::Scalar?regs:vector_regs;
        return bank.at(r.first)|(std::uint64_t(bank.at(r.first+1))<<32);
    }
    void pair(tensilelite::codegen::Reg r,std::uint64_t x) {
        auto& bank=r.bank==tensilelite::codegen::Bank::Scalar?regs:vector_regs;
        bank.at(r.first)=x;
        bank.at(r.first+1)=x>>32;
    }
    std::uint32_t read(const tensilelite::codegen::Operand& x) const {
        if(const auto* r=std::get_if<tensilelite::codegen::Reg>(&x))
            return (r->bank==tensilelite::codegen::Bank::Scalar?regs:vector_regs).at(r->first);
        return std::uint32_t(std::get<std::int64_t>(x));
    }
    void run(const tensilelite::codegen::ReferenceProgram& program) {
        run(program.instructions,false,{},program.formats);
    }
    void run(const tensilelite::codegen::Sequence& program,bool stop_before_vector=false,
             std::string_view stop_before_opcode={},
             std::span<const tensilelite::codegen::ReferenceFormat> formats={}) {
        namespace cg=tensilelite::codegen;
        const auto& nodes=program.nodes();
        if(!formats.empty() && formats.size()!=nodes.size())
            throw std::logic_error("batch test instruction metadata count mismatch");
        for(auto cursor=nodes.begin();cursor!=nodes.end();++cursor) {
            if(std::holds_alternative<cg::Label>(*cursor)) continue;
            const auto& instruction=std::get<cg::Instruction>(*cursor);
            const auto& a=instruction.operands;
            const auto& op=instruction.opcode;
            if(op==stop_before_opcode) return;
            if(stop_before_vector && op.starts_with("v_")) return;
            if(op=="s_endpgm") return;
            if(op=="s_waitcnt") {
                if(verify_buffer_waits) retire_buffer_operations(a);
                continue;
            }
            if(op=="s_setprio" || op=="s_nop" || op=="s_barrier") continue;
            const std::string_view modifier=formats.empty()?std::string_view{}:
                formats[static_cast<std::size_t>(cursor-nodes.begin())].instruction_modifier;
            if(op.starts_with("s_cmp_") || op.starts_with("s_cmpk_")) {
                const auto left=read(a.at(0)),right=read(a.at(1));
                if(op=="s_cmp_eq_u32") carry=left==right;
                else if(op=="s_cmpk_eq_u32")
                    carry=left==std::uint32_t(std::bit_cast<std::int16_t>(std::uint16_t(right)));
                else if(op=="s_cmp_lg_u32") carry=left!=right;
                else if(op=="s_cmp_lt_u32") carry=left<right;
                else if(op=="s_cmp_ge_u32") carry=left>=right;
                else if(op=="s_cmpk_gt_u32") carry=left>(right&0xffffu);
                else if(op=="s_cmp_ge_i32") carry=std::bit_cast<std::int32_t>(left)>=std::bit_cast<std::int32_t>(right);
                else if(op=="s_cmp_gt_i32") carry=std::bit_cast<std::int32_t>(left)>std::bit_cast<std::int32_t>(right);
                else throw std::logic_error("unsupported batch test scalar comparison");
                continue;
            }
            if(op.starts_with("v_")) {
                run_vector_instruction(instruction,modifier);
                continue;
            }
            if(op=="ds_read_b32") {
                if(exec_active)
                    vector_regs.at(std::get<cg::Reg>(a.at(0)).first)=lds.at(read(a.at(1))+lds_offset(modifier));
                continue;
            }
            if(op=="buffer_store_dword" || op=="buffer_load_dword") {
                if(exec_active) run_buffer_instruction(instruction);
                continue;
            }
            if(op=="s_mov_b64" && std::holds_alternative<std::string>(a.at(0))) {
                if(std::get<std::string>(a.at(0))!="exec")
                    throw std::logic_error("unsupported batch test special register");
                exec_active=(std::get<std::int64_t>(a.at(1))&1)!=0;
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
            } else if(op=="s_and_b64") {
                const auto masked=pair(std::get<cg::Reg>(a.at(1)))&pair(std::get<cg::Reg>(a.at(2)));
                pair(dest,masked);
                carry=masked!=0;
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
            } else if(op=="s_sext_i32_i16") {
                const auto value=std::bit_cast<std::int16_t>(std::uint16_t(read(a.at(1))));
                regs.at(dest.first)=std::uint32_t(value);
            } else if(op=="s_cmov_b32") {
                if(carry) regs.at(dest.first)=read(a.at(1));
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

private:
    // The tested schedules count outstanding loads and stores together in VMEM waits.
    std::vector<std::optional<unsigned>> pending_buffer_ops;

    void run_buffer_instruction(const tensilelite::codegen::Instruction& instruction) {
        namespace cg=tensilelite::codegen;
        const auto& a=instruction.operands;
        const auto srd=std::get<cg::Reg>(a.at(2));
        const auto offset=std::uint64_t(read(a.at(1)))+read(a.at(3));
        const auto address=pair(srd)+offset;
        const auto in_range=offset+sizeof(std::uint32_t)<=read(srd.part(2));
        if(instruction.opcode=="buffer_store_dword") {
            if(in_range) stores.emplace_back(address,read(a.at(0)));
            if(verify_buffer_waits) pending_buffer_ops.emplace_back(std::nullopt);
            return;
        }
        const auto destination=std::get<cg::Reg>(a.at(0)).first;
        const auto value=in_range?static_cast<std::uint32_t>(memory.at(address)):0u;
        if(in_range) buffer_reads.emplace_back(address,value);
        if(verify_buffer_waits) pending_buffer_ops.emplace_back(destination);
        vector_regs.at(destination)=value;
    }

    void retire_buffer_operations(const std::vector<tensilelite::codegen::Operand>& operands) {
        for(const auto& operand:operands) {
            if(const auto value=std::get_if<std::int64_t>(&operand); value && *value==0) {
                pending_buffer_ops.clear();
                continue;
            }
            const auto text=std::get_if<std::string>(&operand);
            if(!text) continue;
            if(*text=="0") {
                pending_buffer_ops.clear();
                continue;
            }
            constexpr std::string_view prefix="vmcnt(";
            const auto start=text->find(prefix);
            if(start==std::string::npos) continue;
            const auto digits=start+prefix.size();
            const auto end=text->find(')',digits);
            const auto outstanding=parse_u32(std::string_view(*text).substr(digits,end-digits),10);
            if(outstanding<pending_buffer_ops.size())
                pending_buffer_ops.erase(pending_buffer_ops.begin(),pending_buffer_ops.end()-outstanding);
        }
    }

    static std::uint32_t lds_offset(std::string_view modifier) {
        constexpr std::string_view prefix="offset:";
        if(!modifier.starts_with(prefix)) throw std::logic_error("expected a test LDS byte offset");
        return parse_u32(modifier.substr(prefix.size()),10);
    }

    static std::uint32_t parse_u32(std::string_view text,int base) {
        std::uint32_t result{};
        const auto end=text.data()+text.size();
        const auto parsed=std::from_chars(text.data(),end,result,base);
        if(parsed.ec!=std::errc{} || parsed.ptr!=end) throw std::logic_error("invalid test immediate");
        return result;
    }

    float read_f32(const tensilelite::codegen::Operand& operand) const {
        const auto* text=std::get_if<std::string>(&operand);
        if(!text) return std::bit_cast<float>(read(operand));
        if(text->starts_with("0x"))
            return std::bit_cast<float>(parse_u32(std::string_view(*text).substr(2),16));
        float result{};
        const auto end=text->data()+text->size();
        const auto parsed=std::from_chars(text->data(),end,result);
        if(parsed.ec!=std::errc{} || parsed.ptr!=end) throw std::logic_error("invalid test float immediate");
        return result;
    }

    static std::uint32_t truncate_to_u32(double value) {
        if(!(value>=0 && value<double(std::uint64_t{1}<<32)))
            throw std::logic_error("batch test float-to-integer conversion out of range");
        return static_cast<std::uint32_t>(value);
    }

    void run_vector_instruction(const tensilelite::codegen::Instruction& instruction,std::string_view modifier) {
        namespace cg=tensilelite::codegen;
        const auto& op=instruction.opcode;
        const auto& a=instruction.operands;
        if(op=="v_readfirstlane_b32") {
            if(!exec_active) throw std::logic_error("batch test readfirstlane needs an active lane");
            regs.at(std::get<cg::Reg>(a.at(0)).first)=read(a.at(1));
            return;
        }
        if(op=="v_cmp_eq_f32") {
            assert(std::get<std::string>(a.at(2))=="0.0");
            alpha_is_zero=exec_active && std::bit_cast<float>(read(a.at(1)))==0.0f;
            return;
        }
        if(!exec_active) return;
        if(op=="v_cmpx_eq_u32" || op=="v_cmpx_gt_u32" || op=="v_cmpx_ge_u32") {
            const auto left=read(a.at(1)),right=read(a.at(2));
            if(op=="v_cmpx_eq_u32") exec_active=left==right;
            else if(op=="v_cmpx_gt_u32") exec_active=left>right;
            else exec_active=left>=right;
            return;
        }
        const auto dest=std::get<cg::Reg>(a.at(0));
        if(op=="v_cmp_lt_u32") {
            pair(dest,read(a.at(1))<read(a.at(2)));
            return;
        }
        const auto f32=[&](unsigned i) { return read_f32(a.at(i)); };
        const auto f64=[&](unsigned i) { return std::bit_cast<double>(pair(std::get<cg::Reg>(a.at(i)))); };
        auto& low=vector_regs.at(dest.first);
        if(op=="v_mov_b32") low=read(a.at(1));
        else if(op=="v_add_u32") low=read(a.at(1))+read(a.at(2));
        else if(op=="v_add_co_u32") low=read(a.at(2))+read(a.at(3));
        else if(op=="v_add_lshl_u32") low=(read(a.at(1))+read(a.at(2)))<<(read(a.at(3))&31u);
        else if(op=="v_and_b32") low=read(a.at(1))&read(a.at(2));
        else if(op=="v_lshrrev_b32") low=read(a.at(2))>>(read(a.at(1))&31u);
        else if(op=="v_lshlrev_b32") low=read(a.at(2))<<(read(a.at(1))&31u);
        else if(op=="v_cndmask_b32")
            low=read(a.at((pair(std::get<cg::Reg>(a.at(3)))&1u)?2:1));
        else if(op=="v_accvgpr_read_b32") {
            const std::string_view operand=std::get<std::string>(a.at(1));
            unsigned index=0;
            if(!operand.starts_with("acc"))
                throw std::logic_error("batch test expected an accumulator operand");
            const auto end=operand.data()+operand.size();
            const auto parsed=std::from_chars(operand.data()+3,end,index);
            if(parsed.ec!=std::errc{} || parsed.ptr!=end)
                throw std::logic_error("invalid batch test accumulator operand");
            low=accumulator_regs.at(index);
        } else if(op=="v_sub_u32") low=read(a.at(1))-read(a.at(2));
        else if(op=="v_mul_lo_u32") low=read(a.at(1))*read(a.at(2));
        else if(op=="v_mul_u32_u24") low=(read(a.at(1))&0xffffffu)*(read(a.at(2))&0xffffffu);
        else if(op=="v_mad_u32_u24") low=(read(a.at(1))&0xffffffu)*(read(a.at(2))&0xffffffu)+read(a.at(3));
        else if(op=="v_cvt_f32_u32") low=std::bit_cast<std::uint32_t>(float(read(a.at(1))));
        else if(op=="v_rcp_iflag_f32") low=std::bit_cast<std::uint32_t>(1.0f/f32(1));
        else if(op=="v_mul_f32") low=std::bit_cast<std::uint32_t>(f32(1)*f32(2));
        else if(op=="v_add_f32") low=std::bit_cast<std::uint32_t>(f32(1)+f32(2));
        else if(op=="v_min_f32") low=std::bit_cast<std::uint32_t>(std::fmin(f32(1),f32(2)));
        else if(op=="v_max_f32") low=std::bit_cast<std::uint32_t>(std::fmax(f32(1),f32(2)));
        else if(op=="v_exp_f32") low=std::bit_cast<std::uint32_t>(std::exp2(f32(1)));
        else if(op=="v_rcp_f32") low=std::bit_cast<std::uint32_t>(1.0f/f32(1));
        else if(op=="v_fma_f32") low=std::bit_cast<std::uint32_t>(std::fma(f32(1),f32(2),f32(3)));
        else if(op=="v_fmac_f32") {
            const auto source=std::get<cg::Reg>(a.at(1)).first;
            if(verify_buffer_waits && std::ranges::find(pending_buffer_ops,std::optional{source})!=pending_buffer_ops.end())
                throw std::logic_error("batch test used a C load before its VMEM wait");
            low=std::bit_cast<std::uint32_t>(std::fma(f32(1),f32(2),f32(0)));
        }
        else if(op=="v_pk_mul_f32") {
            if(modifier!="op_sel_hi:[0,1,1]") throw std::logic_error("unsupported test packed multiply layout");
            const auto source=std::get<cg::Reg>(a.at(2));
            const auto alpha=f32(1);
            const auto high=std::bit_cast<float>(vector_regs.at(source.part(1).first));
            low=std::bit_cast<std::uint32_t>(alpha*f32(2));
            vector_regs.at(dest.part(1).first)=std::bit_cast<std::uint32_t>(alpha*high);
        }
        else if(op=="v_cvt_u32_f32") low=truncate_to_u32(f32(1));
        else if(op=="v_cvt_f64_u32") pair(dest,std::bit_cast<std::uint64_t>(double(read(a.at(1)))));
        else if(op=="v_rcp_f64") pair(dest,std::bit_cast<std::uint64_t>(1.0/f64(1)));
        else if(op=="v_mul_f64") pair(dest,std::bit_cast<std::uint64_t>(f64(1)*f64(2)));
        else if(op=="v_cvt_u32_f64") low=truncate_to_u32(f64(1));
        else throw std::logic_error("unsupported batch test vector instruction");
    }
};
