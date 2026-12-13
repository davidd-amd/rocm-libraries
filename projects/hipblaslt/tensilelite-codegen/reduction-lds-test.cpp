// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/control-configuration.hpp"
#include "app/ordinary-launch.hpp"
#include "app/k0-reduction-lds.hpp"
#include "app/k1-launch-setup.hpp"

#include <cassert>

namespace codegen=tensilelite::codegen;

namespace {
std::array<std::uint32_t,4> addresses(const codegen::ReductionLdsSetup& setup,unsigned wavefront,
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
        if(op.opcode=="v_readfirstlane_b32") {
            result=first-first%wavefront;
            continue;
        }
        if(op.opcode=="v_mov_b32" || op.opcode=="s_mov_b32") {
            result=first;
            continue;
        }
        const auto second=value(args[2]);
        if(op.opcode=="v_and_b32") result=first&second;
        else if(op.opcode=="s_lshr_b32") result=first>>second;
        else if(op.opcode=="s_mul_i32") result=first*second;
        else if(op.opcode=="v_lshrrev_b32") result=second>>first;
        else if(op.opcode=="v_lshlrev_b32") result=second<<first;
        else if(op.opcode=="v_lshl_add_u32") result=(first<<second)+value(args[3]);
        else if(op.opcode=="v_mul_u32_u24" || op.opcode=="v_mul_lo_u32") result=first*second;
        else if(op.opcode=="v_add_u32") result=first+second;
        else throw std::logic_error("unknown LDS address instruction in direct test");
    }
    throw std::logic_error("missing LDS workgroup-count boundary");
}

void check_wave_separated_addresses() {
    const auto& geometry=tensilelite::app::k1_lds_geometry;
    codegen::RoutedFields fields{};
    fields.m=codegen::s(24);
    fields.n=codegen::s(25);
    const auto registers=codegen::k1::launch_lds_registers(fields);
    const auto setup=codegen::emit_reduction_lds_setup(registers,geometry);
    const auto lds_a=[](unsigned elements) { return 2*elements+(2*elements/128)*8; };
    const auto lds_b=[](unsigned elements) { return 1152+2*elements+(2*elements/128)*32; };
    for(unsigned lane=0;lane<64;++lane) {
        const std::array expected{
            lds_a(32*(lane%16)+4*(lane/16)),lds_b((lane%16)+64*(lane/16)),
            lds_a(32*(lane/8)+4*(lane%8)),lds_b(16*(lane/2)+8*(lane%2))};
        assert(addresses(setup,geometry.wavefront,registers,lane)==expected);
    }
    auto invalid=geometry;
    invalid.tensor[0].write_lane_divisor=3;
    try {
        (void)codegen::emit_reduction_lds_setup(registers,invalid);
        assert(false && "unsupported non-power-of-two lane divisor accepted");
    } catch(const std::invalid_argument&) {}
}

void check_ordinary_16x16_addresses() {
    constexpr auto bindings=codegen::ordinary::launch_bindings(tensilelite::app::k0_16x16_configuration);
    constexpr auto layout=bindings.lds;
    static_assert(layout.tensor_stride_bytes==1152);
    static_assert(layout.bank_bytes==4096);
    static_assert(layout.allocated_bytes==6400);
    static_assert(bindings.entry.serial.first==34);
    static_assert(bindings.aliases.staging_words_a==8);
    static_assert(bindings.aliases.staging_words_b==8);
    static_assert(bindings.scalar_offsets[0].first==66 && bindings.scalar_offsets[0].width==7);
    static_assert(bindings.scalar_offsets[1].first==73 && bindings.scalar_offsets[1].width==7);

    constexpr auto geometry=codegen::k0::ordinary_lds_geometry(tensilelite::app::k0_16x16_configuration,layout);
    codegen::RoutedFields fields{};
    fields.m=codegen::s(24);
    fields.n=codegen::s(25);
    const auto registers=codegen::ordinary::launch_lds_registers(fields,bindings);
    const auto setup=codegen::emit_reduction_lds_setup(registers,geometry);
    const auto lds_a=[](unsigned bytes) { return bytes+(bytes/128)*8; };
    const auto lds_b=[](unsigned bytes) { return 1152+bytes+(bytes/256)*32; };
    for(unsigned lane=0;lane<64;++lane) {
        const std::array expected{
            lds_a(64*(lane%16)+8*(lane/16)),lds_b(2*(lane%16)+128*(lane/16)),
            lds_a(2*lane),lds_b(2*lane)};
        assert(addresses(setup,64,registers,lane)==expected);
    }
}
}

int main() {
    constexpr auto bindings=codegen::ordinary::launch_bindings(tensilelite::app::k0_configuration);
    static_assert(bindings.lds.allocated_bytes==12672);
    static_assert(bindings.entry.serial.first==26);
    static_assert(bindings.scalar_offsets[1].first==69);
    codegen::RoutedFields fields{};
    fields.m=codegen::s(24);
    fields.n=codegen::s(25);
    const auto registers=codegen::ordinary::launch_lds_registers(fields,bindings);
    const auto setup=codegen::emit_reduction_lds_setup(registers,codegen::k0::lds_geometry);
    constexpr std::array lanes{0u,15u,16u,31u,32u,63u,64u,128u,255u};
    constexpr std::array<std::array<std::uint32_t,4>,9> expected{{
        {0,2176,0,2176},{1016,2206,30,2206},{8,2464,32,2208},{1024,2494,62,2238},
        {16,2752,64,2240},{1040,3070,126,2302},{1088,2176,136,2304},{0,2208,272,2464},
        {2128,3102,534,2718}}};
    for(std::size_t i=0;i<lanes.size();++i)
        assert(addresses(setup,codegen::k0::lds_geometry.wavefront,registers,lanes[i])==expected[i]);
    auto invalid=registers;
    invalid.read_addresses[0]=invalid.vector_scratch.part(0);
    try {
        (void)codegen::emit_reduction_lds_setup(invalid,codegen::k0::lds_geometry);
        assert(false && "LDS write would clobber scratch");
    } catch(const std::invalid_argument&) {
    }
    check_wave_separated_addresses();
    check_ordinary_16x16_addresses();
}
