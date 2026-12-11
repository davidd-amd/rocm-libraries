// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-beta-zero-output.hpp"
#include "output-test-lane.hpp"

#include <cassert>

namespace {
namespace cg=tensilelite::codegen;
namespace ot=cg::output_test;
using ot::Lane;

constexpr cg::Reg exit_register=cg::s(96);
constexpr std::uint32_t normal_exit=1,beta_active_exit=2;
struct Program {
    ot::Bindings bindings;
    cg::ReferenceProgram body;
};

Program make_program() {
    auto bindings=ot::make_bindings();
    const auto& [fields,tile,setup]=bindings;
    auto body=cg::k0::emit_beta_zero_output(setup,tile,fields);
    for(const auto& node:body.instructions.nodes()) {
        if(const auto* instruction=std::get_if<cg::Instruction>(&node)) {
            const auto& opcode=instruction->opcode;
            assert(!opcode.starts_with("buffer_load") && !opcode.starts_with("flat_load") &&
                   !opcode.starts_with("global_load"));
        }
    }
    // These exits stand in for the next output region and record which branch was reached.
    body.label("label_GW_B1_GSU1");
    body.emit("s_mov_b32",{exit_register,std::int64_t(beta_active_exit)});
    body.emit("s_endpgm",{});
    body.label("label_GW_End_2");
    body.emit("s_mov_b32",{exit_register,std::int64_t(normal_exit)});
    body.emit("s_endpgm",{});
    return {std::move(bindings),std::move(body)};
}

Machine execute(const Program& program,Lane lane,unsigned activation,std::uint32_t beta_bits) {
    auto machine=ot::make_lane(program.bindings,lane,activation,beta_bits);
    machine.run(program.body);
    return machine;
}

void expect_beta_zero_stores(const Machine& machine,Lane lane,std::span<const float> values) {
    assert(machine.regs[exit_register.first]==normal_exit);
    assert(machine.buffer_reads.empty());
    ot::expect_stores(machine,lane,values);
}

void check_raw_beta(const Program& program) {
    constexpr Lane interior{65,35,9,4};
    constexpr std::array expected{-1.25f,-0.25f,0.75f,1.75f};
    expect_beta_zero_stores(execute(program,interior,0,0x00000000),interior,expected);
    for(const auto nonzero_beta:{0x80000000u,0x3f800000u}) {
        const auto machine=execute(program,interior,0,nonzero_beta);
        assert(machine.regs[exit_register.first]==beta_active_exit);
        assert(machine.loads==0 && machine.buffer_reads.empty() && machine.stores.empty());
    }
}

void check_activation_paths(const Program& program) {
    struct Case { unsigned activation; std::array<float,4> values; };
    // These values use alpha=2, scale=0.5 and bias=-0.25 before activation.
    constexpr std::array cases{
        Case{0,{-1.25f,-0.25f,0.75f,1.75f}},
        Case{3,{-0.1322858f,-0.10032465f,0.57996056f,1.67979538f}},
        Case{5,{0.0f,0.0f,0.75f,1.75f}},
        Case{6,{0.22270014f,0.4378235f,0.6791787f,0.8519528f}},
        Case{11,{-0.27837517f,-0.10945587f,0.50938402f,1.4909174f}},
        Case{13,{-0.5f,-0.25f,0.75f,1.25f}},
    };
    for(const auto& test:cases) {
        constexpr Lane interior{65,35,9,4},m_edge{65,35,64,4},n_edge{65,35,9,32},corner{65,35,64,32};
        for(const auto lane:{interior,m_edge})
            expect_beta_zero_stores(execute(program,lane,test.activation,0),lane,test.values);
        for(const auto lane:{n_edge,corner})
            expect_beta_zero_stores(execute(program,lane,test.activation,0),lane,std::span(test.values).first(3));
    }
    constexpr Lane outside_m{65,35,65,4},outside_corner{65,35,65,32},outside_n{65,35,9,36};
    for(const auto lane:{outside_m,outside_corner,outside_n})
        expect_beta_zero_stores(execute(program,lane,0,0),lane,{});
}
} // namespace

int main() {
    const auto program=make_program();
    check_raw_beta(program);
    check_activation_paths(program);
}
