// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reduction-lds.hpp"

#include <cassert>

namespace codegen=tensilelite::codegen;

namespace {
std::array<std::uint32_t,4> addresses(const codegen::ReductionLdsSetup& setup,
                                     const codegen::ReductionLdsRegisters& r,std::uint32_t lane) {
    std::array<std::uint32_t,codegen::kPrototypeRegisterBound> vgpr{},sgpr{};
    const auto reg=[&](codegen::Reg role)->std::uint32_t& {
        return (role.bank==codegen::Bank::Vector?vgpr:sgpr)[role.first];
    };
    const auto value=[&](const codegen::Operand& operand) {
        if(const auto* role=std::get_if<codegen::Reg>(&operand)) return reg(*role);
        return static_cast<std::uint32_t>(std::get<std::int64_t>(operand));
    };
    reg(r.serial)=lane;
    for(const auto& node:setup.instructions.instructions.nodes()) {
        const auto& op=std::get<codegen::Instruction>(node);
        const auto& args=op.operands;
        const auto destination=std::get<codegen::Reg>(args[0]);
        if(op.opcode=="v_mov_b32" && destination.first==r.vector_scratch.part(8).first) {
            return {reg(setup.read_addresses[0]),reg(setup.read_addresses[1]),
                    reg(setup.write_addresses[0]),reg(setup.write_addresses[1])};
        }
        auto& result=reg(destination);
        if(op.opcode=="v_add_co_u32") {
            result=value(args[2])+value(args[3]);
            continue;
        }
        const auto first=value(args[1]);
        if(op.opcode=="v_mov_b32" || op.opcode=="s_mov_b32") {
            result=first;
            continue;
        }
        const auto second=value(args[2]);
        if(op.opcode=="v_and_b32") result=first&second;
        else if(op.opcode=="v_lshrrev_b32") result=second>>first;
        else if(op.opcode=="v_lshlrev_b32") result=second<<first;
        else if(op.opcode=="v_lshl_add_u32") result=(first<<second)+value(args[3]);
        else if(op.opcode=="v_mul_u32_u24" || op.opcode=="v_mul_lo_u32") result=first*second;
        else if(op.opcode=="v_add_u32") result=first+second;
        else throw std::logic_error("unknown LDS address instruction in direct test");
    }
    throw std::logic_error("missing LDS workgroup-count boundary");
}
}

int main() {
    const codegen::ReductionLdsRegisters registers{codegen::v(26),codegen::v(6,10),codegen::s(16),
        {codegen::v(4),codegen::v(5)},{codegen::v(2),codegen::v(3)},
        {codegen::s(24),codegen::s(25)},{codegen::s(14),codegen::s(15)}};
    const auto setup=codegen::emit_reduction_lds_setup(registers,codegen::k0::lds_geometry);
    constexpr std::array lanes{0u,15u,16u,31u,32u,63u,64u,128u,255u};
    constexpr std::array<std::array<std::uint32_t,4>,9> expected{{
        {0,2176,0,2176},{1016,2206,30,2206},{8,2464,32,2208},{1024,2494,62,2238},
        {16,2752,64,2240},{1040,3070,126,2302},{1088,2176,136,2304},{0,2208,272,2464},
        {2128,3102,534,2718}}};
    for(std::size_t i=0;i<lanes.size();++i)
        assert(addresses(setup,registers,lanes[i])==expected[i]);
    auto invalid=registers;
    invalid.read_addresses[0]=invalid.vector_scratch.part(0);
    try {
        (void)codegen::emit_reduction_lds_setup(invalid,codegen::k0::lds_geometry);
        assert(false && "LDS write would clobber scratch");
    } catch(const std::invalid_argument&) {
    }
}
