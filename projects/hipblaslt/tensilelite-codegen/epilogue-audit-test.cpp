// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-output.hpp"
#include "output-test-lane.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <sstream>

namespace {
namespace cg = tensilelite::codegen;
namespace ot = cg::output_test;

constexpr std::array c_values{1.0f, -2.0f, 8.0f, -3.0f};
constexpr ot::Lane full{65, 35, 9, 4}, row_edge{33, 35, 32, 4}, column_edge{33, 33, 32, 32};
constexpr ot::Lane outside_row{33, 35, 33, 4}, outside_column{33, 33, 32, 36};
constexpr std::uint32_t plus_zero = 0x00000000, minus_zero = 0x80000000, active_beta = 0xbf000000;

struct EpilogueCase {
    unsigned activation;
    float scale, staged_bias;
    std::array<float, 4> beta_zero, beta_active;
};

constexpr std::array cases{
    EpilogueCase{0, 1.0f, 0.0f, {-2.0f, 0.0f, 2.0f, 4.0f}, {-2.5f, 1.0f, -2.0f, 5.5f}},
    EpilogueCase{3, 0.25f, -0.25f, {-0.170039446f, -0.100324649f, 0.149675351f, 0.579960554f},
                 {-0.132285799f, 0.579960554f, -0.000219252f, 2.222798669f}},
    EpilogueCase{5, 1.0f, 0.5f, {0.0f, 0.5f, 2.5f, 4.5f}, {0.0f, 1.5f, 0.0f, 6.0f}},
    EpilogueCase{6, 1.0f, 0.0f, {0.119202922f, 0.5f, 0.880797078f, 0.98201379f},
                 {0.07585818f, 0.731058579f, 0.119202922f, 0.995929862f}},
    EpilogueCase{11, 1.0f, 0.0f, {-0.238405844f, 0.0f, 1.761594156f, 3.92805516f},
                 {-0.18964545f, 0.731058579f, -0.238405844f, 5.477614243f}},
    EpilogueCase{13, 1.0f, 0.0f, {-0.5f, 0.0f, 1.25f, 1.25f}, {-0.5f, 1.0f, -0.5f, 1.25f}},
};

std::uint64_t c_address(ot::Lane lane, unsigned element) {
    return ot::c_base + 4 * (lane.x + (lane.y + element) * ot::stride_c);
}

void check_lane(const ot::Bindings& bindings, const cg::ReferenceProgram& program,
                ot::Lane lane, const EpilogueCase& scenario, std::uint32_t beta) {
    auto machine = ot::make_lane(bindings, lane, scenario.activation, beta, scenario.scale);
    machine.verify_buffer_waits = true;
    const auto index = (lane.x % 32) * 4 + bindings.setup.bias_lds_offset;
    machine.lds[index] = std::bit_cast<std::uint32_t>(scenario.staged_bias);
    const unsigned count = lane.x < lane.m && lane.y < lane.n ? std::min(4u, lane.n - lane.y) : 0;
    for(unsigned i = 0; beta && i < count; ++i)
        machine.memory.emplace(c_address(lane, i), std::bit_cast<std::uint32_t>(c_values[i]));
    machine.run(program);
    const auto& expected = beta == active_beta ? scenario.beta_active : scenario.beta_zero;
    ot::expect_stores(machine, lane, std::span(expected).first(count));
    assert(machine.buffer_reads.size() == (beta ? count : 0));
    for(unsigned i = 0; i < machine.buffer_reads.size(); ++i) {
        assert(machine.buffer_reads[i].first == c_address(lane, i));
        assert(machine.buffer_reads[i].second == std::bit_cast<std::uint32_t>(c_values[i]));
    }
}

void check_staging(const cg::OutputSetup& setup) {
    const auto& staging = setup.scale_and_bias;
    const auto& nodes = staging.instructions.nodes();
    const auto find = [&](std::string_view op, cg::Reg first, std::size_t after = 0) {
        for(std::size_t i = after; i < nodes.size(); ++i) {
            const auto* inst = std::get_if<cg::Instruction>(&nodes[i]);
            if(!inst || inst->opcode != op) continue;
            const auto* reg = std::get_if<cg::Reg>(&inst->operands[0]);
            if(reg && reg->bank == first.bank && reg->first == first.first && reg->width == first.width)
                return i;
        }
        throw std::logic_error("missing epilogue staging instruction");
    };
    const auto operand = [&](std::size_t i, std::size_t j) -> const cg::Operand& {
        return std::get<cg::Instruction>(nodes[i]).operands[j];
    };
    const auto scale = find("s_cmp_eq_u64", setup.epilogue.address_scale.reg);
    const auto bias = find("s_cmp_eq_u64", setup.epilogue.address_bias.reg, scale + 1);
    const auto fp32 = find("s_cmpk_lg_u32", setup.epilogue.bias_type.reg, bias + 1);
    const auto full_load = find("buffer_load_dword", cg::v(4), fp32 + 1);
    const auto fp16 = find("s_cmpk_lg_u32", setup.epilogue.bias_type.reg, full_load + 1);
    const auto half_load = find("buffer_load_short_d16", cg::v(4), fp16 + 1);
    const auto extend = find("v_cvt_f32_f16", cg::v(4), half_load + 1);
    const auto stage_bias = find("ds_write_b32", cg::v(8), extend + 1);
    const auto identity = find("v_cndmask_b32", cg::v(5), stage_bias + 1);
    const auto stage_scale = find("ds_write_b32", cg::v(8), identity + 1);
    assert(std::get<std::int64_t>(operand(scale, 1)) == 0 && std::get<std::int64_t>(operand(bias, 1)) == 0);
    assert(std::get<std::int64_t>(operand(fp32, 1)) == 0 && std::get<std::int64_t>(operand(fp16, 1)) == 4);
    for(auto load : {full_load, half_load})
        assert(std::get<cg::Reg>(operand(load, 2)).first == setup.epilogue.srd_bias.reg.first);
    assert(staging.formats[stage_bias].instruction_modifier == "offset:0");
    assert(std::get<std::string>(operand(identity, 1)) == "1.0");
    assert(staging.formats[stage_scale].instruction_modifier == "offset:1024");
}

void check_optimized(const ot::Bindings& bindings) {
    const auto output = cg::k0::emit_optimized_output(bindings.setup, bindings.tile, bindings.fields);
    auto machine = ot::make_lane(bindings, full, 0, plus_zero, 0.25f);
    machine.regs[bindings.fields.alpha.first] = std::bit_cast<std::uint32_t>(1.0f);
    machine.run(output);
    ot::expect_stores(machine, full, std::array{-0.5f, -0.25f, 0.0f, 0.25f});
    assert(machine.buffer_reads.empty());
}
}

int main() {
    const auto bindings = ot::make_bindings();
    auto ordinary = cg::k0::emit_output(bindings.setup, bindings.tile, bindings.fields);
    auto program = std::move(ordinary.beta_zero);
    program.instructions.append(ordinary.beta_active.instructions);
    program.formats.insert(program.formats.end(), ordinary.beta_active.formats.begin(), ordinary.beta_active.formats.end());
    program.emit("s_endpgm", {});
    const auto* raw_beta = std::get_if<cg::Instruction>(&program.instructions.nodes().front());
    assert(raw_beta && raw_beta->opcode == "s_cmpk_eq_u32");
    assert(std::get<cg::Reg>(raw_beta->operands[0]).first == bindings.fields.beta.first);
    assert(std::get<std::int64_t>(raw_beta->operands[1]) == 0);
    std::ostringstream relu;
    relu << cg::activate(cg::Activation::Relu, cg::v(24), cg::v(25), cg::s(61), cg::s(62));
    assert(relu.str() == "  v_max_f32 v24, v24, 0\n");
    check_staging(bindings.setup);
    check_optimized(bindings);
    for(const auto& scenario : cases)
        for(auto lane : {full, row_edge, column_edge, outside_row, outside_column})
            for(auto beta : {plus_zero, minus_zero, active_beta})
                check_lane(bindings, program, lane, scenario, beta);
    std::cout << "epilogue-variants\n";
}
