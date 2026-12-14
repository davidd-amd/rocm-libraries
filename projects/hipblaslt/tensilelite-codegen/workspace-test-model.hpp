// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "workspace.hpp"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <map>

namespace tensilelite::test {

namespace c=tensilelite::codegen;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;

enum class workspace_exit { fallthrough, final_epilogue, kernel_end };

struct workspace_machine {
    std::array<std::uint32_t, c::prototype_register_bound> scalar{}, vector{};
    std::array<std::uint32_t, 4> accumulators{0xc3a00000, 0x44500000, 0x3f800000, 0xc0000000};
    std::vector<std::pair<std::uint64_t, std::uint32_t>> stores;
    unsigned clipped=0;
    bool scc=false, exec=true;

    auto& word(c::register_operand r) {
        return (r.bank==c::operand_bank::scalar ? scalar : vector).at(r.first);
    }
    std::uint64_t read(c::register_operand r) {
        if (r.width==1) return word(r);
        REQUIRE(r.width==2);
        return std::uint64_t(word(r))|(std::uint64_t(word(r.part(1)))<<32);
    }
    void write(c::register_operand r, std::uint64_t n) {
        word(r)=static_cast<std::uint32_t>(n);
        if (r.width==2) word(r.part(1))=static_cast<std::uint32_t>(n>>32);
        else REQUIRE(r.width==1);
    }

    workspace_exit run(const c::kernel_assembly& assembly, c::accumulator_range agpr,
        std::string_view direct={}, std::string_view end={}) {
        std::map<std::string_view, std::size_t> labels;
        std::vector<const c::assembly_instruction*> program;
        for (const auto& section:assembly.sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section))
                labels.emplace(label->name, program.size());
            if (const auto* body=std::get_if<c::reference_instructions>(&section))
                for (const auto& node:body->sequence.nodes()) program.push_back(&std::get<c::assembly_instruction>(node));
        }
        unsigned budget=500;
        for (std::size_t pc=0;pc<program.size();) {
            REQUIRE(budget--);
            const auto& inst=*program[pc++];
            const auto& op=inst.opcode;
            const auto reg=[&](unsigned i) { return std::get<c::register_operand>(inst.operands.at(i)); };
            const auto text=[&](unsigned i) { return std::get<std::string>(inst.operands.at(i)); };
            const auto value=[&](unsigned i) -> std::uint64_t {
                const auto& operand=inst.operands.at(i);
                if (const auto* r=std::get_if<c::register_operand>(&operand)) return read(*r);
                return static_cast<std::uint32_t>(std::get<std::int64_t>(operand));
            };
            const auto put=[&](std::uint64_t n) { write(reg(0), n); };
            if (op=="s_branch" || op=="s_cbranch_scc1" || op=="s_cbranch_scc0") {
                if ((op=="s_cbranch_scc1" && !scc) || (op=="s_cbranch_scc0" && scc)) continue;
                const auto target=text(0);
                if (target==direct && !direct.empty()) return workspace_exit::final_epilogue;
                pc=labels.at(target);
            } else if (op=="s_getpc_b64") {
                REQUIRE(pc+3<program.size());
                REQUIRE((program[pc]->opcode=="s_add_i32" && std::get<std::string>(program[pc]->operands[1])==end));
                REQUIRE((program[pc+1]->opcode=="s_add_u32" && program[pc+2]->opcode=="s_addc_u32"));
                REQUIRE(program[pc+3]->opcode=="s_setpc_b64");
                return workspace_exit::kernel_end;
            } else if (op=="s_mov_b64") {
                if (std::holds_alternative<c::register_operand>(inst.operands[0])) put(value(1));
                else { REQUIRE((text(0)=="exec" && value(1)==0xffffffffu)); exec=true; }
            } else if (op=="s_mov_b32") put(value(1));
            else if (op.starts_with("v_") && !exec) continue;
            // The split quotient uses single-lane FP32 reciprocals for small uniform inputs.
            else if (op=="v_cvt_f32_u32") put(std::bit_cast<std::uint32_t>(float(value(1))));
            else if (op=="v_rcp_iflag_f32") {
                put(std::bit_cast<std::uint32_t>(1.0f/std::bit_cast<float>(std::uint32_t(value(1)))));
            } else if (op=="v_mul_f32") {
                const auto f=[&](unsigned i) { return std::bit_cast<float>(std::uint32_t(value(i))); };
                put(std::bit_cast<std::uint32_t>(f(1)*f(2)));
            } else if (op=="v_cvt_u32_f32") put(std::uint32_t(std::bit_cast<float>(std::uint32_t(value(1)))));
            else if (op=="v_mul_u32_u24") put((value(1)&0xffffffu)*(value(2)&0xffffffu));
            else if (op=="v_sub_u32") put(value(1)-value(2));
            else if (op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="v_lshrrev_b32") put(value(2)>>value(1));
            else if (op=="v_lshlrev_b32") put(value(2)<<value(1));
            else if (op=="v_and_b32") put(value(1)&value(2));
            else if (op=="v_cmpx_eq_u32" || op=="v_cmpx_gt_u32") {
                REQUIRE(text(0)=="exec");
                exec=op=="v_cmpx_eq_u32" ? value(1)==value(2) : value(1)>value(2);
            } else if (op=="v_readfirstlane_b32") put(value(1));
            else if (op=="s_and_b32") {
                const auto bits=value(1)&value(2);
                put(bits);
                scc=bits!=0;
            } else if (op=="s_and_b64") put(value(1)&value(2));
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_cmp_lg_u32") scc=value(0)!=value(1);
            else if (op=="s_cmp_gt_i32") scc=std::int32_t(value(0))>std::int32_t(value(1));
            else if (op=="s_cmp_ge_i32") scc=std::int32_t(value(0))>=std::int32_t(value(1));
            else if (op=="s_sext_i32_i16") put(std::uint32_t(std::int16_t(value(1))));
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_cmov_b32") { if (scc) put(value(1)); }
            else if (op=="s_setprio") REQUIRE(value(0)==0);
            else if (op=="s_cmp_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_ge_u32") scc=value(0)>=value(1);
            else if (op=="s_cmpk_gt_u32") scc=value(0)>value(1);
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_mul_i32") put(value(1)*value(2));
            else if (op=="s_mul_hi_u32") put((value(1)*value(2))>>32);
            else if (op=="s_lshl_b64" || op=="s_lshl_b32") put(value(1)<<value(2));
            else if (op=="s_sub_u32" || op=="s_subb_u32") {
                const auto a=value(1), b=value(2)+(op=="s_subb_u32" && scc);
                put(a-b);
                scc=a<b;
            }
            else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=value(1)+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="v_add_u32") put(value(1)+value(2));
            else if (op=="v_add_co_u32") { REQUIRE(text(1)=="vcc"); put(value(2)+value(3)); }
            else if (op=="v_add_lshl_u32") put((value(1)+value(2))<<value(3));
            else if (op=="v_mov_b32") put(value(1));
            else if (op=="v_cmp_lt_u32") put(value(1)<value(2));
            else if (op=="v_cndmask_b32") put(value(value(3) ? 2 : 1));
            else if (op=="v_accvgpr_read_b32") {
                const auto from=text(1);
                REQUIRE(from.starts_with("acc"));
                put(accumulators.at(std::stoul(from.substr(3))-agpr.first));
            } else if (op=="buffer_store_dword") {
                const auto desc=reg(2);
                const auto offset=value(1);
                REQUIRE((desc.width==4 && value(3)==0));
                if (offset>=word(desc.part(2))) ++clipped;
                else stores.emplace_back(read(make_scalar_register_operand(register_index{desc.first}, register_count{2}))+offset, value(0));
            } else if (op=="s_waitcnt") REQUIRE(text(0)=="lgkmcnt(0)");
            else if (op=="s_nop") REQUIRE(value(0)==0);
            else throw std::runtime_error("unmodeled workspace instruction: "+op);
        }
        return workspace_exit::fallthrough;
    }
};

} // namespace tensilelite::test
