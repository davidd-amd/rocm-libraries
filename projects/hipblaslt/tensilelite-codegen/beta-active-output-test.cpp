// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-output.hpp"
#include "output-test-lane.hpp"

namespace {
namespace cg=tensilelite::codegen;
namespace ot=cg::output_test;
using ot::Lane;

constexpr std::array matrix_c{1.0f,-2.0f,8.0f,-3.0f};
constexpr auto nonzero_beta=std::bit_cast<std::uint32_t>(-0.5f);
constexpr Lane interior{65,35,9,4},m_edge{65,35,64,4},n_edge{65,35,9,32},corner{65,35,64,32};

cg::ReferenceProgram compose_output(const ot::Bindings& bindings) {
    const auto& [fields,tile,setup]=bindings;
    auto ordinary=cg::k0::emit_output(setup,tile,fields);
    auto body=std::move(ordinary.beta_zero);
    body.instructions.append(ordinary.beta_active.instructions);
    body.formats.insert(body.formats.end(),ordinary.beta_active.formats.begin(),ordinary.beta_active.formats.end());
    body.emit("s_endpgm",{});
    return body;
}

std::uint64_t c_address(Lane lane,unsigned element) {
    return ot::c_base+4*(lane.x+(lane.y+element)*ot::stride_c);
}

Machine execute(const ot::Bindings& bindings,const cg::ReferenceProgram& body,Lane lane,
                unsigned activation,std::uint32_t beta_bits) {
    auto machine=ot::make_lane(bindings,lane,activation,beta_bits,0.25f);
    machine.verify_buffer_waits=true;
    for(unsigned i=0;i<matrix_c.size();++i) {
        if(lane.x<lane.m && lane.y+i<lane.n)
            machine.memory.emplace(c_address(lane,i),std::bit_cast<std::uint32_t>(matrix_c[i]));
    }
    machine.run(body);
    return machine;
}

void expect_reads(const Machine& machine,Lane lane,unsigned count) {
    assert(machine.buffer_reads.size()==count);
    for(unsigned i=0;i<count;++i) {
        const auto [address,value]=machine.buffer_reads[i];
        assert(address==c_address(lane,i) && value==std::bit_cast<std::uint32_t>(matrix_c[i]));
    }
}

void check_raw_zero(const ot::Bindings& bindings,const cg::ReferenceProgram& body) {
    constexpr std::array expected{-0.75f,-0.25f,0.25f,0.75f};
    const auto plus_zero=execute(bindings,body,interior,0,0x00000000);
    const auto minus_zero=execute(bindings,body,interior,0,0x80000000);
    ot::expect_stores(plus_zero,interior,expected);
    ot::expect_stores(minus_zero,interior,expected);
    expect_reads(plus_zero,interior,0);
    expect_reads(minus_zero,interior,4);
}

void check_activation_paths(const ot::Bindings& bindings,const cg::ReferenceProgram& body) {
    struct Case { unsigned activation; std::array<float,4> values; };
    // The unactivated values use alpha=2, scale=0.25, beta=-0.5 and bias=-0.25.
    constexpr std::array cases{
        Case{0,{-1.25f,0.75f,-3.75f,2.25f}},
        Case{3,{-0.132285797f,0.579960555f,-0.000219252f,2.22279867f}},
        Case{5,{0.0f,0.75f,0.0f,2.25f}},
        Case{6,{0.222700139f,0.679178699f,0.02297737f,0.904650535f}},
        Case{11,{-0.278375174f,0.509384024f,-0.086165137f,2.035463704f}},
        Case{13,{-0.5f,0.75f,-0.5f,1.25f}},
    };
    for(const auto& test:cases) {
        for(const auto lane:{interior,m_edge,n_edge,corner}) {
            const unsigned valid=std::min(4u,lane.n-lane.y);
            const auto machine=execute(bindings,body,lane,test.activation,nonzero_beta);
            expect_reads(machine,lane,valid);
            ot::expect_stores(machine,lane,std::span(test.values).first(valid));
        }
    }
    constexpr Lane outside_m{65,35,65,4},outside_corner{65,35,65,32},outside_n{65,35,9,36};
    for(const auto lane:{outside_m,outside_corner,outside_n}) {
        const auto machine=execute(bindings,body,lane,0,nonzero_beta);
        expect_reads(machine,lane,0);
        ot::expect_stores(machine,lane,{});
    }
}
} // namespace

int main() {
    const auto bindings=ot::make_bindings();
    const auto body=compose_output(bindings);
    check_raw_zero(bindings,body);
    check_activation_paths(bindings,body);
}
