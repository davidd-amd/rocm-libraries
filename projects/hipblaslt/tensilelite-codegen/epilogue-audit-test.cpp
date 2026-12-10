// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"
#include "output-setup-test-model.hpp"

#include <iostream>

namespace {

namespace o=tensilelite::test::ordinary_output;
namespace model=tensilelite::test::output_setup;
namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using model::require;

struct Audit {
    o::Fixture fixture;
    c::OutputVariantInputs inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,fixture.setup);
    c::OrdinaryOutput output=app::emit_k0_ordinary_output(fixture.route,fixture.traversal,fixture.setup);
    c::KernelAssembly variants=output.beta_zero;

    Audit() {
        variants.sections.insert(variants.sections.end(),output.beta_active.sections.begin(),output.beta_active.sections.end());
    }

    o::LaneResult run(o::LaneCase request,bool scale=false,unsigned bias_type=0,
                      std::optional<std::uint32_t> bias_data={}) const {
        constexpr std::uint64_t scale_base=0x120000001000,bias_base=0x120000002000;
        const auto& e=output.setup.epilogue;
        const auto& mapped=fixture.traversal.partition.mapped;
        const unsigned m=request.edge ? 32 : 0;
        model::Machine stager;
        stager.reg(mapped.x.range)=stager.reg(mapped.y.range)=request.edge ? 1 : 0;
        stager.reg(inputs.m.range)=request.edge ? 33 : 64;
        stager.pair(e.scale.range,scale ? scale_base : 0);
        stager.pair(e.bias.range,bias_data ? bias_base : 0);
        stager.reg(e.bias_type.range)=bias_type;
        stager.memory.emplace(scale_base+4*m,0x40000000u);
        if (bias_data) stager.memory.emplace(bias_base+(bias_type==4 ? 2 : 4)*m,*bias_data);
        stager.run(model::Program(output.staging.instructions));
        require(stager.lds.size()==2,"stage bias and alpha-vector scale into two LDS words");
        const auto bias=stager.lds.at(0),scale_value=stager.lds.at(1024);
        require(scale_value==(scale ? 0x40000000u : 0x3f800000u),"supplied scale or identity must be staged");
        require((bias_data && bias!=0) || (!bias_data && bias==0),"absent bias must stage zero; supplied bias must load");
        request.bias=std::bit_cast<float>(bias);
        request.scale=std::bit_cast<float>(scale_value);
        const auto exit=app::k0_beta_active_labels.output_end;
        auto result=o::run_lane(variants,inputs,request,exit);
        require(result.exit==exit,"both beta arms must reach the store join");
        return result;
    }
};

void expect_values(const o::LaneResult& r,float expected,std::string_view description) {
    require(r.stores.size()==4,"the in-bounds lane must store all four elements");
    for (const auto& [address,value]:r.stores)
        require(std::abs(value-expected)<2e-6f,description);
}

void check_route_and_scaling(const Audit& a) {
    const model::Program beta(a.output.beta_zero);
    const auto& cmp=*beta.instructions.at(0).first;
    const auto& branch=*beta.instructions.at(1).first;
    const auto beta_reg=std::get<c::Reg>(cmp.operands.at(0));
    require(cmp.opcode=="s_cmpk_eq_u32" && beta_reg.first==a.inputs.beta.range.first &&
            std::get<std::int64_t>(cmp.operands.at(1))==0 && branch.opcode=="s_cbranch_scc0" &&
            std::get<std::string>(branch.operands.at(0))==app::k0_beta_active_entry,
            "raw beta word must be compared with zero before branching to beta-active");

    const auto zero=a.run({});
    const auto negative_zero=a.run({.beta_bits=0x80000000u});
    require(zero.c_offsets.empty() && zero.read_c.empty(),"positive zero must not issue a C element read");
    require(negative_zero.read_c==std::vector<std::uint64_t>{0x100000,0x100100,0x100200,0x100300},
            "negative zero must issue the beta-active C element reads");
    expect_values(zero,1.5f,"absent bias and identity alpha-vector scale");
    expect_values(negative_zero,1.5f,"negative zero arithmetic with finite C");
    expect_values(a.run({.alpha=0.25f}),0.75f,"scalar alpha must scale the accumulator");
    expect_values(a.run({},true),3.0f,"supplied alpha-vector scale must be consumed");
    expect_values(a.run({},true,0,0xc0800000u),-1.0f,"FP32 bias must be added after scaling");
    expect_values(a.run({},true,4,0x7e00c400u),-1.0f,"FP16 bias must use its low word");
}

void check_activation_and_mask(const Audit& a) {
    struct Row { c::Activation type; float value; };
    constexpr std::array rows{
        Row{c::Activation::None,-1},Row{c::Activation::Gelu,-0.158808f},Row{c::Activation::Relu,0},
        Row{c::Activation::Sigmoid,0.2689414f},Row{c::Activation::Silu,-0.2689414f},Row{c::Activation::Clamp,-0.5f}};
    for (const auto [type,expected]:rows) {
        using c::s;
        using c::v;
        auto activation=c::activate(type,v(24),v(25),s(61),s(62));
        if (type==c::Activation::Relu) {
            const auto& clamp=std::get<c::Instruction>(activation.nodes().at(0));
            require(activation.nodes().size()==1 && clamp.opcode=="v_max_f32" &&
                    std::get<std::int64_t>(clamp.operands.at(2))==0,"direct ReLU must clamp negative values to zero");
        }
        c::KernelAssembly direct;
        const auto count=activation.nodes().size();
        direct.sections.emplace_back(c::ReferenceInstructions{std::move(activation),std::vector<c::ReferenceNodeStyle>(count)});
        model::Machine single;
        single.reg(v(24))=model::f32(-1);
        single.reg(s(61))=model::f32(-0.5f);
        single.reg(s(62))=model::f32(0.75f);
        single.run(model::Program(direct));
        require(std::abs(std::bit_cast<float>(single.reg(v(24)))-expected)<2e-6f,"direct activation literal");
        // 3 * 0.5 * 2 + 6 * 0.5 - 7 = -1. ReLU before bias would store -1.
        expect_values(a.run({.beta_bits=0x3f000000u,.activation=static_cast<unsigned>(type)},true,0,0xc0e00000u),
                      expected,"D must store the activated sum after alpha, beta and bias");
    }

    const auto edge=a.run({.beta_bits=0x3f000000u,.edge=true});
    require(edge.c_offsets==std::vector<std::uint64_t>{128,384,0xfffff000,0xfffff000},"C edge offsets");
    require(edge.d_offsets==std::vector<std::uint64_t>{128,448,0xfffff000,0xfffff000},"D edge offsets");
    require(edge.read_c==std::vector<std::uint64_t>{0x100080,0x100180},"masked C reads must have no effect");
    require(edge.stores==std::vector<std::pair<std::uint64_t,float>>{{0x200080,4.5f},{0x2001c0,4.5f}},
            "masked D stores must have no effect");
}

} // namespace

int main() try {
    const Audit audit;
    check_route_and_scaling(audit);
    check_activation_and_mask(audit);
    std::cout<<"epilogue beta, scale, bias, activation and store literals passed\n";
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
