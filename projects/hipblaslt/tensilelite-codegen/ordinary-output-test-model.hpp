// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "ordinary-output-fixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <map>

namespace tensilelite::test::ordinary_output {

struct lane_grid {
    std::array<unsigned,2> size,tiles,mapped;
};

struct lane_case {
    std::uint32_t beta_bits=0;
    unsigned activation=0;
    bool edge=false;
    float scale=2,bias=-4,c=6,alpha=0.5f;
    float accumulator=3.0f;
    unsigned serial=0;
    std::optional<lane_grid> grid={};
};

struct lane_result {
    std::vector<std::uint64_t> read_c;
    std::vector<std::uint64_t> c_offsets,d_offsets;
    std::vector<std::pair<std::uint32_t,bool>> edge_offsets; // Address and predicate before clipping.
    std::vector<std::pair<std::uint64_t,float>> stores;
    std::string exit;
};

inline lane_result run_lane(const c::kernel_assembly& program,const c::output_variant_inputs& bindings,
    const lane_case& test,std::string_view exit,std::string_view external_active={},
    std::optional<c::register_operand> serial={}) {
    std::array<std::uint32_t,c::prototype_register_bound> sgpr{},vgpr{};
    const auto word=[&](c::register_operand r)->std::uint32_t& { return (r.bank==c::operand_bank::scalar ? sgpr : vgpr).at(r.first); };
    const auto integer=[&](c::register_operand r)->std::uint64_t {
        return word(r)|(r.width==2 ? std::uint64_t(word(r.part(1)))<<32 : std::uint64_t{0});
    };
    const auto write=[&](c::register_operand r,std::uint64_t bits) {
        word(r)=static_cast<std::uint32_t>(bits);
        if (r.width==2) word(r.part(1))=static_cast<std::uint32_t>(bits>>32);
        else REQUIRE(r.width==1);
    };
    const auto fbits=[](float x) { return std::bit_cast<std::uint32_t>(x); };
    const auto c_desc=bindings.descriptors[0].range,d_desc=bindings.descriptors[1].range;
    const auto& lane=bindings.lanes;
    word(bindings.alpha_pair.range)=fbits(test.alpha);
    word(bindings.beta.range)=test.beta_bits;
    const auto grid=test.grid.value_or(test.edge ? lane_grid{{33,34},{2,2},{1,1}} : lane_grid{{64,64},{2,2},{0,0}});
    word(bindings.m.range)=grid.size[0];
    word(bindings.n.range)=grid.size[1];
    word(bindings.tiles_x.range)=grid.tiles[0];
    word(bindings.tiles_y.range)=grid.tiles[1];
    word(bindings.mapped_x.range)=grid.mapped[0];
    word(bindings.mapped_y.range)=grid.mapped[1];
    word(bindings.stride_c_n.range)=64;
    word(bindings.stride_d_n.range)=80;
    word(bindings.activation_type.range)=test.activation;
    word(bindings.activation_alpha.range)=fbits(-0.5f);
    word(bindings.activation_beta.range)=fbits(0.75f);
    word(lane.m)=word(lane.n)=test.edge ? 32 : 0;
    if (serial) word(*serial)=test.serial;
    word(c_desc)=0x100000;
    word(d_desc)=0x200000;

    std::map<std::string_view,std::size_t> labels;
    std::vector<std::pair<const c::assembly_instruction*,const c::reference_node_style*>> sequence;
    for (const auto& section:program.sections) {
        if (const auto* label=std::get_if<c::reference_label>(&section))
            labels.emplace(label->name,sequence.size());
        if (const auto* body=std::get_if<c::reference_instructions>(&section)) {
            const auto& nodes=body->sequence.nodes();
            for (std::size_t i=0;i<nodes.size();++i)
                sequence.emplace_back(&std::get<c::assembly_instruction>(nodes[i]),
                    body->styles.empty() ? nullptr : &body->styles.at(i));
        }
    }
    lane_result result;
    bool scc=false;
    for (std::size_t pc=0;pc<sequence.size();) {
        const auto [instruction,style]=sequence[pc++];
        const auto& inst=*instruction;
        const auto& op=inst.opcode;
        const auto reg=[&](unsigned i) { return std::get<c::register_operand>(inst.operands.at(i)); };
        const auto text=[&](unsigned i) { return std::get<std::string>(inst.operands.at(i)); };
        const auto arg=[&](unsigned i)->std::uint64_t {
            if (const auto* r=std::get_if<c::register_operand>(&inst.operands.at(i))) return integer(*r);
            return static_cast<std::uint32_t>(std::get<std::int64_t>(inst.operands[i]));
        };
        const auto f=[&](unsigned i)->float {
            if (const auto* literal=std::get_if<std::string>(&inst.operands.at(i))) {
                if (literal->starts_with("0x"))
                    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(*literal,nullptr,16)));
                return std::stof(*literal);
            }
            if (const auto* number=std::get_if<std::int64_t>(&inst.operands.at(i))) return static_cast<float>(*number);
            return std::bit_cast<float>(static_cast<std::uint32_t>(arg(i)));
        };
        const auto put=[&](std::uint64_t bits) { write(reg(0),bits); };
        const auto putf=[&](float value) { put(fbits(value)); };
        if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
            if ((op=="s_cbranch_scc0" && scc) || (op=="s_cbranch_scc1" && !scc)) continue;
            const auto target=text(0);
            if (target==exit || target==external_active) { result.exit=target; return result; }
            pc=labels.at(target);
        } else if (op=="s_cmpk_eq_u32") scc=arg(0)==arg(1);
        else if (op=="s_cmp_ge_u32") scc=arg(0)>=arg(1);
        else if (op=="s_cmpk_gt_u32") scc=arg(0)>arg(1);
        else if (op=="s_cselect_b32") put(arg(scc ? 1 : 2));
        else if (op=="s_and_b32" || op=="s_and_b64") put(arg(1)&arg(2));
        else if (op=="s_mul_i32") put(arg(1)*arg(2));
        else if (op=="s_add_u32" || op=="s_addc_u32") {
            const auto sum=arg(1)+arg(2)+(op=="s_addc_u32" && scc);
            put(sum);
            scc=sum>>32;
        } else if (op=="s_lshl_b32") put(arg(1)<<arg(2));
        else if (op=="v_add_co_u32") { REQUIRE(text(1)=="vcc"); put(arg(2)+arg(3)); }
        else if (op=="v_add_u32") put(arg(1)+arg(2));
        else if (op=="v_sub_u32") put(arg(1)-arg(2));
        else if (op=="v_and_b32") put(arg(1)&arg(2));
        else if (op=="v_lshrrev_b32") put(arg(2)>>arg(1));
        else if (op=="v_mul_lo_u32") put(arg(1)*arg(2));
        else if (op=="v_lshlrev_b32") put(arg(2)<<arg(1));
        else if (op=="v_add_lshl_u32") put((arg(1)+arg(2))<<arg(3));
        else if (op=="v_mov_b32") put(arg(1));
        else if (op=="v_cmp_lt_u32" || op=="v_cmp_le_u32")
            put(op=="v_cmp_lt_u32" ? arg(1)<arg(2) : arg(1)<=arg(2));
        else if (op=="v_cndmask_b32") {
            const bool predicate=arg(3)&1;
            if (arg(1)==static_cast<std::uint32_t>(bindings.buffer_oob.value))
                result.edge_offsets.emplace_back(static_cast<std::uint32_t>(arg(2)),predicate);
            put(arg(predicate ? 2 : 1));
        }
        else if (op=="v_accvgpr_read_b32") {
            const auto source=text(1);
            REQUIRE(source.starts_with("acc"));
            const auto first=bindings.accumulators.first;
            const auto index=std::stoul(source.substr(3));
            REQUIRE((index>=first && index<first+bindings.accumulators.width));
            putf(test.accumulator);
        } else if (op=="v_pk_mul_f32") {
            // K0 op_sel_hi broadcasts the low alpha word for both elements.
            REQUIRE((style && style->modifier));
            const auto& packed=std::get<c::reference_packed_high_select>(*style->modifier);
            REQUIRE((packed.lanes==std::array{false,true,true}));
            for (unsigned lane_index=0;lane_index<2;++lane_index) {
                const auto value=std::bit_cast<float>(word(reg(2).part(lane_index)));
                word(reg(0).part(lane_index))=fbits(f(1)*value);
            }
        } else if (op=="ds_read_b32") {
            const auto lds=arg(1);
            REQUIRE(lds==4*test.serial); // Fixtures use serial 0 or 1 in the first wave.
            // Distinguish bias and scale using the typed trailing offset.
            // Both layout loads remain independent of the chosen beta route.
            REQUIRE((style && style->memory_offset));
            const auto offset=style->memory_offset->bytes;
            REQUIRE((offset==bindings.bias_lds || offset==bindings.scale_lds));
            putf(offset==bindings.bias_lds ? test.bias : test.scale);
        } else if (op=="buffer_load_dword") {
            REQUIRE(reg(2).first==c_desc.first);
            result.c_offsets.push_back(arg(1));
            if (arg(1)==static_cast<std::uint32_t>(bindings.buffer_oob.value)) putf(0);
            else {
                result.read_c.push_back(integer(c::make_scalar_register_operand(c::register_index{c_desc.first},c::register_count{2}))+arg(1));
                putf(test.c);
            }
        } else if (op=="buffer_store_dword") {
            REQUIRE(reg(2).first==d_desc.first);
            result.d_offsets.push_back(arg(1));
            if (arg(1)!=static_cast<std::uint32_t>(bindings.buffer_oob.value))
                result.stores.emplace_back(integer(c::make_scalar_register_operand(c::register_index{d_desc.first},c::register_count{2}))+arg(1),f(0));
        } else if (op=="v_mul_f32") putf(f(1)*f(2));
        else if (op=="v_add_f32") putf(f(1)+f(2));
        else if (op=="v_exp_f32") putf(std::exp2(f(1)));
        else if (op=="v_rcp_f32") putf(1.0f/f(1));
        else if (op=="v_min_f32") putf(std::fmin(f(1),f(2)));
        else if (op=="v_max_f32") putf(std::fmax(f(1),f(2)));
        else if (op=="v_fma_f32") putf(std::fma(f(1),f(2),f(3)));
        else if (op=="v_fmac_f32") putf(std::fma(f(1),f(2),f(0)));
        else if (op!="s_waitcnt" && op!="s_barrier" && op!="s_nop")
            throw std::runtime_error("unexpected output operation: "+op);
    }
    throw std::runtime_error("output fixture did not reach a route exit");
}

inline constexpr std::array activation_codes{0u,3u,5u,6u,11u,13u};
inline constexpr std::array activation_values{-1.0f,-0.158808f,0.0f,0.2689414f,-0.2689414f,-0.5f};

inline void check_stores(const lane_result& result,bool edge,float expected) {
    REQUIRE(result.stores.size()==(edge ? 2u : 4u));
    for (unsigned i=0;i<result.stores.size();++i) {
        REQUIRE(result.stores[i].first==0x200000+320*i+(edge ? 128 : 0));
        REQUIRE(std::abs(result.stores[i].second-expected)<2e-6f);
    }
}

inline void check_narrow_tile(const fixture& fixture,bool beta_active) {
    auto entry=fixture.entry.bindings;
    entry.serial.range=c::make_vector_register_operand(c::register_index{30});
    const auto setup=app::emit_k0_output_setup(entry,fixture.route,fixture.traversal,fixture.batch,narrow_output_config);
    const auto inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,setup);
    REQUIRE((inputs.bias_lds==0 && inputs.scale_lds==512));
    const auto output=app::emit_k0_ordinary_output(fixture.route,fixture.traversal,setup);
    auto program=c::emit_output_lane_mapping(
        {entry.serial,inputs.mapped_x,inputs.mapped_y,inputs.stride_c_n,inputs.stride_d_n,narrow_output_config.tile},
        {inputs.lanes,c::make_vector_register_operand(c::register_index{4}),c::make_vector_register_operand(c::register_index{5}),c::make_scalar_register_operand(c::register_index{8})});
    program.sections.insert(program.sections.end(),output.beta_zero.sections.begin(),output.beta_zero.sections.end());
    program.sections.insert(program.sections.end(),output.beta_active.sections.begin(),output.beta_active.sections.end());
    const auto run=[&](lane_grid grid) {
        return run_lane(program,inputs,{.beta_bits=beta_active ? 0x3f000000u : 0u,.grid=grid},
            app::k0_beta_active_labels.output_end,{},entry.serial.range);
    };
    const auto full=run({{64,48},{2,3},{1,2}});
    const auto before_edge=run({{64,17},{2,2},{1,0}});
    const auto m_edge=run({{48,48},{2,3},{1,2}});
    const auto n_edge=run({{64,17},{2,2},{1,1}});
    REQUIRE((full.edge_offsets.empty() && full.stores.size()==4));
    REQUIRE((before_edge.edge_offsets.empty() && before_edge.stores.size()==4));
    REQUIRE((!m_edge.edge_offsets.empty() && m_edge.stores.size()==4));
    REQUIRE((n_edge.d_offsets==std::vector<std::uint64_t>{128,0xfffff000,0xfffff000,0xfffff000}));
    REQUIRE((n_edge.stores==std::vector<std::pair<std::uint64_t,float>>{{0x200080,beta_active ? 2.0f : -1.0f}}));
    if (beta_active) {
        REQUIRE((n_edge.c_offsets==std::vector<std::uint64_t>{128,0xfffff000,0xfffff000,0xfffff000}));
        REQUIRE((n_edge.read_c==std::vector<std::uint64_t>{0x100080}));
    } else REQUIRE((n_edge.c_offsets.empty() && n_edge.read_c.empty()));
}

} // namespace tensilelite::test::ordinary_output
