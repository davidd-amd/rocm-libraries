// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"
#include "output-setup-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

namespace o=tensilelite::test::ordinary_output;
namespace model=tensilelite::test::output_setup;
namespace c=tensilelite::codegen;
namespace app=tensilelite::app;

struct audit {
    o::fixture fixture;
    c::output_variant_inputs inputs=app::k0_output_variant_inputs(fixture.route, fixture.traversal, fixture.setup);
    c::ordinary_output output=app::emit_k0_ordinary_output(fixture.route, fixture.traversal, fixture.setup);
    c::kernel_assembly variants=output.beta_zero;

    audit() {
        variants.sections.insert(variants.sections.end(), output.beta_active.sections.begin(), output.beta_active.sections.end());
    }

    o::lane_result run(o::lane_case request, bool scale=false, unsigned bias_type=0,
                      std::optional<std::uint32_t> bias_data={}) const {
        constexpr std::uint64_t scale_base=0x120000001000, bias_base=0x120000002000;
        const auto& e=output.setup.epilogue;
        const auto& mapped=fixture.traversal.partition.mapped;
        const unsigned m=request.edge ? 32 : 0;
        model::instruction_machine stager;
        stager.reg(mapped.x.range)=stager.reg(mapped.y.range)=request.edge ? 1 : 0;
        stager.reg(inputs.m.range)=request.edge ? 33 : 64;
        stager.pair(e.scale.range, scale ? scale_base : 0);
        stager.pair(e.bias.range, bias_data ? bias_base : 0);
        stager.reg(e.bias_type.range)=bias_type;
        stager.memory.emplace(scale_base+4*m, 0x40000000u);
        if (bias_data) stager.memory.emplace(bias_base+(bias_type==4 ? 2 : 4)*m, *bias_data);
        stager.run(model::program(output.staging.instructions));
        UNSCOPED_INFO("stage bias and alpha-vector scale into two LDS words");
        REQUIRE(stager.lds.size()==2);
        const auto bias=stager.lds.at(0), scale_value=stager.lds.at(1024);
        UNSCOPED_INFO("supplied scale or identity must be staged");
        REQUIRE(scale_value==(scale ? 0x40000000u : 0x3f800000u));
        UNSCOPED_INFO("absent bias must stage zero; supplied bias must load");
        REQUIRE(((bias_data && bias!=0) || (!bias_data && bias==0)));
        request.bias=std::bit_cast<float>(bias);
        request.scale=std::bit_cast<float>(scale_value);
        const auto exit=app::k0_beta_active_labels.output_end;
        auto result=o::run_lane(variants, inputs, request, exit);
        UNSCOPED_INFO("both beta arms must reach the store join");
        REQUIRE(result.exit==exit);
        return result;
    }
};

void expect_values(const o::lane_result& r, float expected, std::string_view description) {
    UNSCOPED_INFO("the in-bounds lane must store all four elements");
    REQUIRE(r.stores.size()==4);
    for (const auto& [address, value]:r.stores) {
        UNSCOPED_INFO(description);
        REQUIRE(std::abs(value-expected)<2e-6f);
    }
}

void check_route_and_scaling(const audit& a) {
    const model::program beta(a.output.beta_zero);
    const auto& cmp=*beta.instructions.at(0).first;
    const auto& branch=*beta.instructions.at(1).first;
    const auto beta_reg=std::get<c::register_operand>(cmp.operands.at(0));
    UNSCOPED_INFO("raw beta word must be compared with zero before branching to beta-active");
    REQUIRE((cmp.opcode=="s_cmpk_eq_u32" && beta_reg.first==a.inputs.beta.range.first &&
            std::get<std::int64_t>(cmp.operands.at(1))==0 && branch.opcode=="s_cbranch_scc0" &&
            std::get<std::string>(branch.operands.at(0))==app::k0_beta_active_entry));

    const auto zero=a.run({});
    const auto negative_zero=a.run({.beta_bits=0x80000000u});
    UNSCOPED_INFO("positive zero must not issue a C element read");
    REQUIRE((zero.c_offsets.empty() && zero.read_c.empty()));
    UNSCOPED_INFO("negative zero must issue the beta-active C element reads");
    REQUIRE((negative_zero.read_c==std::vector<std::uint64_t>{0x100000, 0x100100, 0x100200, 0x100300}));
    expect_values(zero, 1.5f, "absent bias and identity alpha-vector scale");
    expect_values(negative_zero, 1.5f, "negative zero arithmetic with finite C");
    expect_values(a.run({.alpha=0.25f}), 0.75f, "scalar alpha must scale the accumulator");
    expect_values(a.run({}, true), 3.0f, "supplied alpha-vector scale must be consumed");
    expect_values(a.run({}, true, 0, 0xc0800000u), -1.0f, "FP32 bias must be added after scaling");
    expect_values(a.run({}, true, 4, 0x7e00c400u), -1.0f, "FP16 bias must use its low word");
}

void check_activation_and_mask(const audit& a) {
    struct row { c::activation_kind type; float value; };
    constexpr std::array rows{
        row{c::activation_kind::none, -1}, row{c::activation_kind::gelu, -0.158808f}, row{c::activation_kind::relu, 0},
        row{c::activation_kind::sigmoid, 0.2689414f}, row{c::activation_kind::silu, -0.2689414f}, row{c::activation_kind::clamp, -0.5f}};
    for (const auto [type, expected]:rows) {
        using c::make_scalar_register_operand;
        using c::register_index;
        using c::register_count;
        using c::make_vector_register_operand;
        auto activation=c::activate(type, make_vector_register_operand(register_index{24}), make_vector_register_operand(register_index{25}), make_scalar_register_operand(register_index{61}), make_scalar_register_operand(register_index{62}));
        if (type==c::activation_kind::relu) {
            const auto& clamp=std::get<c::assembly_instruction>(activation.nodes().at(0));
            UNSCOPED_INFO("direct ReLU must clamp negative values to zero");
            REQUIRE((activation.nodes().size()==1 && clamp.opcode=="v_max_f32" &&
                    std::get<std::int64_t>(clamp.operands.at(2))==0));
        }
        c::kernel_assembly direct;
        const auto count=activation.nodes().size();
        direct.sections.emplace_back(c::reference_instructions{std::move(activation), std::vector<c::reference_node_style>(count)});
        model::instruction_machine single;
        single.reg(make_vector_register_operand(register_index{24}))=model::f32(-1);
        single.reg(make_scalar_register_operand(register_index{61}))=model::f32(-0.5f);
        single.reg(make_scalar_register_operand(register_index{62}))=model::f32(0.75f);
        single.run(model::program(direct));
        UNSCOPED_INFO("direct activation literal");
        REQUIRE(std::abs(std::bit_cast<float>(single.reg(make_vector_register_operand(register_index{24})))-expected)<2e-6f);
        // 3 * 0.5 * 2 + 6 * 0.5 - 7 = -1. ReLU before bias would store -1.
        expect_values(a.run({.beta_bits=0x3f000000u, .activation=static_cast<unsigned>(type)}, true, 0, 0xc0e00000u),
                      expected, "D must store the activated sum after alpha, beta and bias");
    }

    const auto edge=a.run({.beta_bits=0x3f000000u, .edge=true});
    UNSCOPED_INFO("C edge offsets");
    REQUIRE((edge.c_offsets==std::vector<std::uint64_t>{128, 384, 0xfffff000, 0xfffff000}));
    UNSCOPED_INFO("D edge offsets");
    REQUIRE((edge.d_offsets==std::vector<std::uint64_t>{128, 448, 0xfffff000, 0xfffff000}));
    UNSCOPED_INFO("masked C reads must have no effect");
    REQUIRE((edge.read_c==std::vector<std::uint64_t>{0x100080, 0x100180}));
    UNSCOPED_INFO("masked D stores must have no effect");
    REQUIRE((edge.stores==std::vector<std::pair<std::uint64_t, float>>{{0x200080, 4.5f}, {0x2001c0, 4.5f}}));
}

} // namespace

TEST_CASE("The epilogue routes beta and consumes the staged bias and scale", "[integration]") {
    check_route_and_scaling(audit{});
}

TEST_CASE("The epilogue applies activation after the affine sum and masks edge lanes", "[integration]") {
    check_activation_and_mask(audit{});
}
