// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <catch2/catch_test_macros.hpp>

#include <bit>

namespace tensilelite::test {

namespace c=tensilelite::codegen;

// Execute the scalar and single-lane instructions used by the argument tests.
// Loads queue their results until an explicit wait publishes them.
struct instruction_machine {
    static constexpr std::uint64_t base=0x1fffffff8;
    std::array<std::optional<std::uint32_t>, 128> scalars{}, vectors{}, pending{};
    std::vector<std::uint32_t> memory;
    std::vector<std::pair<unsigned, unsigned>> loads;
    bool scc=false, vcc=false;

    std::uint64_t read(c::register_operand reg) const {
        REQUIRE(reg.width<=2);
        std::uint64_t value=0;
        for (unsigned i=0;i<reg.width;++i) {
            REQUIRE((reg.bank!=c::operand_bank::scalar || !pending.at(reg.first+i)));
            const auto& bank=reg.bank==c::operand_bank::scalar ? scalars : vectors;
            value|=std::uint64_t(bank.at(reg.first+i).value())<<(i*32);
        }
        return value;
    }
    void write(c::register_operand reg, std::uint64_t value) {
        REQUIRE(reg.width<=2);
        for (unsigned i=0;i<reg.width;++i) {
            REQUIRE((reg.bank!=c::operand_bank::scalar || !pending.at(reg.first+i)));
            auto& bank=reg.bank==c::operand_bank::scalar ? scalars : vectors;
            bank.at(reg.first+i)=static_cast<std::uint32_t>(value>>(i*32));
        }
    }
    void wait() {
        for (unsigned i=0;i<pending.size();++i) if (pending[i]) {
            scalars[i]=pending[i];
            pending[i].reset();
        }
    }
    std::string execute(const c::kernel_assembly& fragment) {
        std::vector<c::node> nodes;
        for (const auto& section:fragment.sections) {
            if (const auto* block=std::get_if<c::reference_instructions>(&section))
                nodes.insert(nodes.end(), block->sequence.nodes().begin(), block->sequence.nodes().end());
            if (const auto* label=std::get_if<c::reference_label>(&section))
                nodes.emplace_back(c::assembly_label{std::string(label->name)});
        }
        unsigned budget=500;
        for (std::size_t pc=0;pc<nodes.size();++pc) {
            REQUIRE(budget > 0);
            --budget;
            const auto* inst=std::get_if<c::assembly_instruction>(&nodes[pc]);
            if (!inst) continue;
            const auto& op=inst->opcode;
            const auto& args=inst->operands;
            const auto value=[&](unsigned i) -> std::uint64_t {
                if (const auto* reg=std::get_if<c::register_operand>(&args.at(i))) return read(*reg);
                return std::get<std::int64_t>(args.at(i));
            };
            const auto dest=[&] { return std::get<c::register_operand>(args.at(0)); };
            const auto put=[&](std::uint64_t x) { write(dest(), x); };
            if (op=="s_branch" || op=="s_cbranch_scc1" || op=="s_cbranch_scc0" || op=="s_cbranch_vccz") {
                if ((op=="s_cbranch_scc1" && !scc) || (op=="s_cbranch_scc0" && scc)
                    || (op=="s_cbranch_vccz" && vcc)) continue;
                const auto& target=std::get<std::string>(args.at(0));
                const auto label=std::find_if(nodes.begin(), nodes.end(), [&](const auto& node) {
                    const auto* l=std::get_if<c::assembly_label>(&node);
                    return l && l->name==target;
                });
                if (label==nodes.end()) return target;
                pc=label-nodes.begin();
            } else if (op == "s_endpgm") {
                return op;
            } else if (op.starts_with("s_load_dword")) {
                const auto address=value(1)+value(2);
                REQUIRE((address>=base && (address-base)%4==0));
                const auto byte=address-base;
                const auto width=dest().width;
                loads.emplace_back(byte, width*4);
                for (unsigned i=0;i<width;++i) {
                    REQUIRE(!pending.at(dest().first+i));
                    pending.at(dest().first+i)=memory.at(byte/4+i);
                }
            } else if (op=="s_waitcnt") {
                REQUIRE(std::get<std::string>(args.at(0))=="lgkmcnt(0)");
                wait();
            } else if (op=="s_mov_b32" || op=="s_mov_b64" || op=="v_mov_b32") put(value(1));
            else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_mul_i32" || op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="s_mul_hi_u32") put((value(1)*value(2))>>32);
            else if (op=="s_lshl_b64" || op=="s_lshl_b32") put(value(1)<<value(2));
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="v_add_co_u32") {
                const auto sum=value(2)+value(3);
                put(sum);
                vcc=sum>>32;
            } else if (op=="v_add_u32") put(value(1)+value(2));
            else if (op=="v_min_i32") {
                const auto signed_dword=[&](unsigned i) { return std::bit_cast<std::int32_t>(std::uint32_t(value(i))); };
                put(std::uint32_t(std::min(signed_dword(1), signed_dword(2))));
            }
            else if (op=="v_lshlrev_b32") put(value(2)<<value(1));
            else if (op=="v_cmp_eq_f32") {
                REQUIRE((std::get<std::string>(args[0])=="vcc" && std::get<std::string>(args[2])=="0.0"));
                vcc=(value(1)&0x7fffffffu)==0;
            }
            else if (op=="s_and_b32") {
                const auto bits=value(1)&value(2);
                put(bits);
                scc=bits!=0;
            } else if (op=="s_add_u32" || op=="s_addc_u32" || op=="s_lshl2_add_u32") {
                const auto sum=(value(1)<<(op=="s_lshl2_add_u32" ? 2 : 0))+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="s_sub_u32" || op=="s_subb_u32") {
                const auto a=value(1), b=value(2)+(op=="s_subb_u32" && scc);
                put(a-b);
                scc=a<b;
            } else FAIL("Unmodeled scalar argument instruction: " << op);
        }
        return {};
    }
};

} // namespace tensilelite::test
