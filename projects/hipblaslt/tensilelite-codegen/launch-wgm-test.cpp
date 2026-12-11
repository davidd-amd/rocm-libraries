// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "launch-wgm.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <sstream>
#include <type_traits>

namespace codegen=tensilelite::codegen;

namespace {
struct Coordinates {
    std::uint32_t x,y,batch;
    bool operator==(const Coordinates&) const=default;
};

Coordinates evaluate_mapping(const codegen::MappedTile& map,const codegen::WorkgroupMapInputs& in,
                    std::uint32_t x_tiles,std::uint32_t y_tiles,std::uint32_t packed,Coordinates input) {
    std::array<std::uint32_t,codegen::kPrototypeRegisterBound> scalar{},vector{};
    std::array<double,codegen::kPrototypeRegisterBound> doubles{};
    const auto reg=[&](codegen::Reg r)->std::uint32_t& { return (r.bank==codegen::Bank::Scalar?scalar:vector).at(r.first); };
    const auto value=[&](const codegen::Operand& op) {
        if(const auto* binding=std::get_if<codegen::Reg>(&op)) return reg(*binding);
        return std::uint32_t(std::get<std::int64_t>(op));
    };
    const auto fp=[&](const codegen::Operand& op)->double& {
        return doubles.at(std::get<codegen::Reg>(op).first);
    };
    reg(map.x)=input.x;
    reg(map.y)=input.y;
    reg(map.batch)=input.batch;
    reg(in.groups_x)=x_tiles;
    reg(in.groups_y)=y_tiles;
    reg(in.packed_mapping)=packed;
    bool scc=false, exec=true;

    const auto& nodes=map.instructions.instructions.nodes();
    for(std::size_t i=0;i<nodes.size();++i) {
        const auto* inst=std::get_if<codegen::Instruction>(&nodes[i]);
        if(!inst) continue;
        const auto& op=inst->opcode;
        const auto& a=inst->operands;
        if(op.starts_with("v_") && !exec) continue;
        if(op=="s_cbranch_scc1" || op=="s_branch") {
            if(op=="s_branch" || scc) {
                const auto& label=std::get<std::string>(a[0]);
                const auto target=std::ranges::find_if(nodes,[&](const auto& node) {
                    const auto* name=std::get_if<codegen::Label>(&node);
                    return name && name->name==label;
                });
                if(target==nodes.end()) throw std::logic_error("missing WGM branch label");
                i=static_cast<std::size_t>(target-nodes.begin());
            }
        } else if(op=="s_mov_b64") {
            assert(std::get<std::string>(a[0])=="exec" && std::get<std::int64_t>(a[1])==-1);
            exec=true;
        } else if(op=="v_cmpx_ge_u32") {
            assert(std::get<std::string>(a[0])=="exec");
            exec=value(a[1])>=value(a[2]);
        } else if(op=="s_cmp_gt_i32") scc=std::int32_t(value(a[0]))>std::int32_t(value(a[1]));
        else if(op=="s_cmp_ge_i32") scc=std::int32_t(value(a[0]))>=std::int32_t(value(a[1]));
        else if(op=="s_cmp_eq_u32") scc=value(a[0])==value(a[1]);
        else if(op=="s_cmp_ge_u32") scc=value(a[0])>=value(a[1]);
        else if(op=="v_cvt_f64_u32") fp(a[0])=value(a[1]);
        else if(op=="v_rcp_f64") fp(a[0])=1.0/fp(a[1]);
        else if(op=="v_mul_f64") fp(a[0])=fp(a[1])*fp(a[2]);
        else {
            auto& dest=reg(std::get<codegen::Reg>(a[0]));
            if(op=="s_mov_b32" || op=="v_readfirstlane_b32") dest=value(a[1]);
            else if(op=="s_sext_i32_i16") dest=std::uint32_t(std::int16_t(value(a[1])));
            else if(op=="s_abs_i32") dest=std::uint32_t(std::abs(std::int32_t(value(a[1]))));
            else if(op=="v_cvt_u32_f64") dest=static_cast<std::uint32_t>(fp(a[1]));
            else if(op=="s_mul_i32" || op=="v_mul_lo_u32") dest=value(a[1])*value(a[2]);
            else if(op=="s_sub_u32" || op=="v_sub_u32") dest=value(a[1])-value(a[2]);
            else if(op=="s_add_u32" || op=="v_add_u32") dest=value(a[1])+value(a[2]);
            else if(op=="s_cselect_b32") dest=scc?value(a[1]):value(a[2]);
            else if(op=="s_cmov_b32") { if(scc) dest=value(a[1]); }
            else throw std::logic_error("unexpected emitted WGM instruction");
        }
    }
    assert(exec);
    return {reg(map.x),reg(map.y),reg(map.batch)};
}

std::uint32_t packed_factor(int factor) {
    return 0x5c1e0000u|std::uint16_t(factor);
}

void check_mapping() {
    static_assert(!std::is_convertible_v<codegen::Reg,codegen::NormalizedTileY>);
    const codegen::WorkgroupMapInputs in{codegen::s(71),codegen::s(72),codegen::s(73),
        {"tile_x","joined_y","tiles_x","tiles_y","mapping_word","map_rows","mapped"}};
    const codegen::WorkgroupMapRegisters scratch{codegen::s(74),codegen::s(75),codegen::s(76),codegen::s(77),codegen::s(78),
                                           codegen::v(38,2),codegen::v(40,2)};
    const auto map=codegen::emit_workgroup_mapping(codegen::s(64),codegen::NormalizedTileY(codegen::s(65)),codegen::s(66),in,scratch);
    assert(map.x.first==64 && map.y.first==65 && map.batch.first==66);
    assert((evaluate_mapping(map,in,3,5,packed_factor(3),{0,4,7})==Coordinates{1,4,7}));
    assert((evaluate_mapping(map,in,5,3,packed_factor(-3),{4,0,7})==Coordinates{4,1,7}));
    assert((evaluate_mapping(map,in,3,5,packed_factor(2),{2,2,7})==Coordinates{1,2,7}));
    assert((evaluate_mapping(map,in,3,5,packed_factor(0),{2,4,7})==Coordinates{2,4,7}));
    assert((evaluate_mapping(map,in,3,5,packed_factor(1),{2,4,7})==Coordinates{2,4,7}));

    constexpr Coordinates expected_normalized{1,0,7};
    assert(evaluate_mapping(map,in,3,5,packed_factor(2),{2,0,7})==expected_normalized);
    assert(evaluate_mapping(map,in,3,5,packed_factor(2),{2,1,7})!=expected_normalized);

    constexpr std::array factors{0,1,-1,2,-2,3,-3,9,-9,-32768,32767};
    for(unsigned x_tiles=1;x_tiles<=7;++x_tiles)
        for(unsigned y_tiles=1;y_tiles<=7;++y_tiles)
            for(const auto factor:factors) {
                std::set<std::pair<std::uint32_t,std::uint32_t>> mapped;
                for(unsigned y=0;y<y_tiles;++y)
                    for(unsigned x=0;x<x_tiles;++x) {
                        const auto out=evaluate_mapping(map,in,x_tiles,y_tiles,packed_factor(factor),{x,y,42});
                        assert(out.x<x_tiles && out.y<y_tiles && out.batch==42);
                        assert(mapped.emplace(out.x,out.y).second);
                    }
                assert(mapped.size()==x_tiles*y_tiles);
            }

    const std::array aliases{
        codegen::ReferenceAlias{"tile_x",map.x},codegen::ReferenceAlias{"joined_y",map.y},
        codegen::ReferenceAlias{"tiles_x",in.groups_x},codegen::ReferenceAlias{"tiles_y",in.groups_y},
        codegen::ReferenceAlias{"mapping_word",in.packed_mapping}};
    std::ostringstream text;
    codegen::render_reference_program(text,map.instructions,aliases);
    assert(text.str().find("s_mov_b32 s74, s[mapping_word]")!=std::string::npos);
    assert(text.str().find("v_cvt_f64_u32 v[40:41], s[joined_y]")!=std::string::npos);
    assert(text.str().find("s_cbranch_scc1 map_rows")!=std::string::npos);

    try {
        (void)codegen::emit_workgroup_mapping(codegen::s(64),codegen::NormalizedTileY(codegen::s(64)),codegen::s(66),in,scratch);
        assert(false && "overlapping coordinates were accepted");
    } catch(const std::invalid_argument&) {
    }
}
}

int main() {
    check_mapping();
}
