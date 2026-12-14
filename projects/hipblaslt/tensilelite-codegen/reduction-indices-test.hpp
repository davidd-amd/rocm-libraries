// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "app/k0-entry.hpp"
#include "app/kernel-configurations.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

namespace tensilelite::test {
namespace index_check {

namespace c=tensilelite::codegen;
namespace a=tensilelite::app;

struct lane_machine {
    std::array<std::uint32_t, 128> vector_regs{}, scalar_regs{};
    bool vcc=false, scc=false;
    unsigned waits=0;

    std::uint32_t& reg(c::register_operand r) {
        REQUIRE(r.width==1);
        return (r.bank==c::operand_bank::scalar ? scalar_regs : vector_regs).at(r.first);
    }
    void execute(const c::kernel_assembly& program) {
        for (const auto& section:program.sections) {
            const auto* stream=std::get_if<c::reference_instructions>(&section);
            if (!stream) continue;
            for (const auto& node:stream->sequence.nodes()) {
                const auto& inst=std::get<c::assembly_instruction>(node);
                const auto& op=inst.opcode;
                const auto value=[&](unsigned i) {
                    const auto& operand=inst.operands.at(i);
                    if (const auto* r=std::get_if<c::register_operand>(&operand)) return reg(*r);
                    return static_cast<std::uint32_t>(std::get<std::int64_t>(operand));
                };
                const auto put=[&](std::uint32_t x) { reg(std::get<c::register_operand>(inst.operands[0]))=x; };
                const auto float_value=[&](unsigned i) { return std::bit_cast<float>(value(i)); };
                const auto put_float=[&](float x) { put(std::bit_cast<std::uint32_t>(x)); };
                if (op=="v_and_b32") put(value(1)&value(2));
                else if (op=="v_lshlrev_b32") put(value(2)<<value(1));
                else if (op=="v_lshrrev_b32") put(value(2)>>value(1));
                else if (op=="v_lshl_add_u32") put((value(1)<<value(2))+value(3));
                else if (op=="v_add_u32") put(value(1)+value(2));
                else if (op=="v_add_co_u32" || op=="v_addc_co_u32") {
                    const auto sum=std::uint64_t(value(2))+value(3)+(op=="v_addc_co_u32" && vcc);
                    put(sum);
                    vcc=sum>>32;
                } else if (op=="v_sub_u32") put(value(1)-value(2));
                else if (op=="v_mul_lo_u32") put(value(1)*value(2));
                else if (op=="s_mul_i32") put(value(1)*value(2));
                else if (op=="v_mul_u32_u24") put((value(1)&0xffffffu)*(value(2)&0xffffffu));
                else if (op=="v_mov_b32" || op=="s_mov_b32" || op=="v_readfirstlane_b32") put(value(1));
                else if (op=="v_cvt_f32_u32") put_float(static_cast<float>(value(1)));
                else if (op=="v_rcp_iflag_f32") put_float(1.0f/float_value(1));
                else if (op=="v_mul_f32") put_float(float_value(1)*float_value(2));
                else if (op=="v_cvt_u32_f32") put(static_cast<std::uint32_t>(float_value(1)));
                else if (op=="v_cmp_ne_u32") vcc=value(1)!=value(2);
                else if (op=="s_lshr_b32") put(value(1)>>value(2));
                else if (op=="s_and_b32") put(value(1)&value(2));
                else if (op=="s_cmp_gt_u32") scc=value(0)>value(1);
                else if (op=="s_addc_u32") {
                    const auto sum=std::uint64_t(value(1))+value(2)+scc;
                    put(sum);
                    scc=sum>>32;
                } else if (op=="s_waitcnt") {
                    REQUIRE(std::get<std::string>(inst.operands[0])=="lgkmcnt(0)");
                    ++waits;
                } else {
                    REQUIRE(op=="s_nop");
                    REQUIRE(value(0)==0);
                }
            }
        }
    }
};

struct lane_expected { unsigned serial, read_a, read_b, write_a, write_b; };
inline constexpr std::array lane_expectations{
    lane_expected{0, 0, 2176, 0, 2176}, lane_expected{1, 64, 2178, 2, 2178},
    lane_expected{15, 1016, 2206, 30, 2206}, lane_expected{16, 8, 2464, 32, 2208},
    lane_expected{31, 1024, 2494, 62, 2238}, lane_expected{32, 16, 2752, 64, 2240},
    lane_expected{63, 1040, 3070, 126, 2302}, lane_expected{64, 1088, 2176, 136, 2304},
    lane_expected{127, 2128, 3070, 262, 2430}, lane_expected{128, 0, 2208, 272, 2464},
    lane_expected{255, 2128, 3102, 534, 2718},
};

inline void addresses(lane_machine& m, const c::reduction_indices& result, const lane_expected& expect) {
    REQUIRE(m.reg(result.read_a.range)==expect.read_a);
    REQUIRE(m.reg(result.read_b.range)==expect.read_b);
    REQUIRE(m.reg(result.write_a.range)==expect.write_a);
    REQUIRE(m.reg(result.write_b.range)==expect.write_b);
}

inline c::reduction_index_inputs ordinary_32x16_indices(const c::kernel_entry_bindings& entry) {
    auto config=a::ordinary_gfx950;
    config.tile={32, 16};
    config.wave_group={2, 1};
    config.workgroup={16, 8, 1};
    REQUIRE(c::validate_configuration(config).empty());
    auto input=a::configure_indices(a::k0_reduction_index_inputs(entry), config);
    input.tile_count=c::static_tile_count::scalar_pow2;
    // B uses the captured 16-column LDS layout. A keeps its K0 layout.
    input.layouts[1].k_stride=64;
    input.layouts[1].write_columns=16;
    input.layouts[1].write_stride=16;
    return input;
}

} // namespace index_check

inline void check_asymmetric_reduction_indices() {
    using namespace index_check;
    const auto entry=c::emit_kernel_entry(a::k0_entry_inputs, a::k0_entry_registers);
    const auto input=ordinary_32x16_indices(entry.bindings);
    const auto regs=a::k0_reduction_index_registers();
    // Lanes 0 and 64 use different A waves but the same B read address.
    constexpr std::array expected{
        lane_expected{0, 0, 2176, 0, 2176}, lane_expected{16, 8, 2304, 32, 2208},
        lane_expected{63, 1040, 2622, 126, 2302}, lane_expected{64, 1088, 2176, 136, 2304},
        lane_expected{127, 2128, 2622, 262, 2430},
    };
    for (const bool grouped:{false, true}) {
        CAPTURE(grouped);
        const auto result=c::emit_reduction_indices(input, regs, grouped);
        for (const auto& expect:expected) {
            CAPTURE(expect.serial);
            lane_machine machine;
            machine.reg(input.serial.range)=expect.serial;
            machine.reg(input.free_sizes.range.part(0))=33;
            machine.reg(input.free_sizes.range.part(1))=17;
            machine.execute(result.instructions);
            addresses(machine, result, expect);
            REQUIRE(machine.reg(result.tile_count_x.range)==2);
            REQUIRE(machine.reg(result.tile_count_y.range)==2);
        }
        // With two waves the old B term adds zero for every legal serial.
        // Check emission as well so the test catches a redundant B wave calculation.
        const auto text=c::render_reference_assembly(result.instructions);
        const auto b=text.find("/* lr1J */");
        const auto end=text.find("/* local read addresses: final offsets a */", b);
        REQUIRE(b!=std::string::npos);
        REQUIRE(end!=std::string::npos);
        REQUIRE(text.find("v_lshl_add_u32 v6, v10, 9, v6")<b);
        const auto b_assignment=std::string_view(text).substr(b, end-b);
        REQUIRE(b_assignment.find("v_lshl_add_u32 v7, v8, 6, v7")!=std::string_view::npos);
        REQUIRE(b_assignment.find("dividedForWaveId")==std::string_view::npos);
    }
}

inline void check_reduction_indices() {
    using namespace index_check;
    const auto entry=c::emit_kernel_entry(a::k0_entry_inputs, a::k0_entry_registers);
    auto in=a::k0_reduction_index_inputs(entry.bindings);
    auto registers=a::k0_reduction_index_registers();
    // Independent noncanonical assignments ensure the emitter uses its
    // typed register inputs for the scratch and returned addresses.
    in.serial.range=c::make_vector_register_operand(c::register_index{44});
    in.free_sizes.range=c::make_scalar_register_operand(c::register_index{58}, c::register_count{3});
    registers.read[0].range=c::make_vector_register_operand(c::register_index{40});
    registers.read[1].range=c::make_vector_register_operand(c::register_index{41});
    registers.write[0].range=c::make_vector_register_operand(c::register_index{42});
    registers.write[1].range=c::make_vector_register_operand(c::register_index{43});
    registers.divide={c::make_vector_register_operand(c::register_index{45}), c::make_vector_register_operand(c::register_index{46}), c::make_vector_register_operand(c::register_index{47}), c::make_vector_register_operand(c::register_index{48})};
    registers.tile_count[0].range=c::make_scalar_register_operand(c::register_index{61});
    registers.tile_count[1].range=c::make_scalar_register_operand(c::register_index{62});

    for (const bool grouped:{false, true}) {
        CAPTURE(grouped);
        const auto result=c::emit_reduction_indices(in, registers, grouped);
        for (const auto& expect:lane_expectations) {
            CAPTURE(expect.serial);
            lane_machine m;
            m.reg(in.serial.range)=expect.serial;
            m.reg(in.free_sizes.range.part(0))=33;
            m.reg(in.free_sizes.range.part(1))=64;
            m.execute(result.instructions);
            addresses(m, result, expect);
            REQUIRE(m.reg(result.tile_count_x.range)==2);
            REQUIRE(m.reg(result.tile_count_y.range)==2);
            REQUIRE(m.reg(result.lane_a_tile)==expect.serial/32);
            REQUIRE(m.reg(result.lane_a_unroll)==expect.serial%32);
            REQUIRE(m.reg(result.lane_b_tile)==expect.serial%32);
            REQUIRE(m.reg(result.lane_b_unroll)==expect.serial/32);
            REQUIRE(m.waits==1);
        }

        lane_machine m;
        m.reg(in.free_sizes.range.part(0))=0;
        m.reg(in.free_sizes.range.part(1))=65;
        m.execute(result.instructions);
        REQUIRE(m.reg(result.tile_count_x.range)==0);
        REQUIRE(m.reg(result.tile_count_y.range)==3);
    }

    in.tile_count=c::static_tile_count::scalar_pow2;
    for (const bool grouped:{false, true}) {
        CAPTURE(grouped);
        const auto product=c::emit_reduction_indices(in, registers, grouped);
        for (const auto& [m_size, n_size, m_tiles, n_tiles]:std::array{
                std::array{0u, 1u, 0u, 1u}, std::array{32u, 33u, 1u, 2u},
                std::array{64u, 65u, 2u, 3u}, std::array{0xffffffe0u, 0xffffffffu, 0x7ffffffu, 0x8000000u}}) {
            CAPTURE(m_size, n_size);
            lane_machine machine;
            machine.reg(in.serial.range)=lane_expectations.back().serial;
            machine.reg(in.free_sizes.range.part(0))=m_size;
            machine.reg(in.free_sizes.range.part(1))=n_size;
            machine.execute(product.instructions);
            addresses(machine, product, lane_expectations.back());
            REQUIRE(machine.reg(product.tile_count_x.range)==m_tiles);
            REQUIRE(machine.reg(product.tile_count_y.range)==n_tiles);
            REQUIRE(machine.waits==1);
        }
    }

    auto bad=registers;
    bad.read[0].range=bad.lane_tile[0];
    REQUIRE_THROWS_AS(c::emit_reduction_indices(in, bad, false), std::invalid_argument);
}

} // namespace tensilelite::test
