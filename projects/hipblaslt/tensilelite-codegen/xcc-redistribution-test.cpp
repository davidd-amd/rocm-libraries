// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "launch-xcc.hpp"

#include <cassert>

namespace cg=tensilelite::codegen;

namespace {
std::uint32_t emulate(const cg::XccRedistribution& xcc,const cg::XccInputs& inputs,
                      std::uint32_t id,std::uint32_t total,std::uint32_t wgm) {
    std::array<std::uint32_t,cg::kPrototypeRegisterBound> sgpr{},vgpr{};
    const auto value=[&](cg::Reg reg)->std::uint32_t& {
        return reg.bank==cg::Bank::Scalar?sgpr[reg.first]:vgpr[reg.first];
    };
    value(inputs.flattened.reg)=id;
    value(inputs.packed_wgm.reg)=wgm;
    value(inputs.total_workgroups)=total;
    const auto& nodes=xcc.instructions.instructions.nodes();
    bool scc=false,exec=true;
    const auto jump=[&](const std::string& name) {
        const auto label=std::ranges::find_if(nodes,[&](const auto& node){
            const auto* branch=std::get_if<cg::Label>(&node);
            return branch && branch->name==name;
        });
        if(label==nodes.end()) throw std::logic_error("missing XCC target");
        return static_cast<std::size_t>(label-nodes.begin());
    };
    for(std::size_t pc=0;pc<nodes.size();++pc) {
        const auto* instruction=std::get_if<cg::Instruction>(&nodes[pc]);
        if(!instruction) continue;
        const auto& op=instruction->opcode;
        const auto& args=instruction->operands;
        const auto reg=[&](unsigned i) { return std::get<cg::Reg>(args.at(i)); };
        const auto u32=[&](unsigned i) {
            if(const auto* source=std::get_if<cg::Reg>(&args.at(i))) return value(*source);
            return static_cast<std::uint32_t>(std::get<std::int64_t>(args.at(i)));
        };
        const auto f64=[&](unsigned i) {
            const auto role=reg(i);
            const auto bits=std::uint64_t(value(role.part(0)))|(std::uint64_t(value(role.part(1)))<<32);
            return std::bit_cast<double>(bits);
        };
        const auto write_f64=[&](double number) {
            const auto bits=std::bit_cast<std::uint64_t>(number);
            value(reg(0).part(0))=static_cast<std::uint32_t>(bits);
            value(reg(0).part(1))=static_cast<std::uint32_t>(bits>>32);
        };
        if(op=="s_branch" || (op=="s_cbranch_scc0" && !scc) || (op=="s_cbranch_scc1" && scc))
            pc=jump(std::get<std::string>(args[0]));
        else if(op=="s_cbranch_scc0" || op=="s_cbranch_scc1") continue;
        else if(op=="s_lshr_b32") value(reg(0))=u32(1)>>u32(2);
        else if(op=="s_lshl_b32") value(reg(0))=u32(1)<<u32(2);
        else if(op=="s_ff1_i32_b32") value(reg(0))=u32(1)?std::countr_zero(u32(1)):UINT32_MAX;
        else if(op=="s_cmp_gt_i32") scc=std::bit_cast<std::int32_t>(u32(0))>std::bit_cast<std::int32_t>(u32(1));
        else if(op=="s_cmp_gt_u32") scc=u32(0)>u32(1);
        else if(op=="s_cmp_ge_u32") scc=u32(0)>=u32(1);
        else if(op=="s_cmp_eq_u32") scc=u32(0)==u32(1);
        else if(op=="s_bfm_b32") value(reg(0))=((1u<<u32(1))-1u)<<u32(2);
        else if(op=="s_and_b32") value(reg(0))=u32(1)&u32(2);
        else if(op=="s_add_u32") value(reg(0))=u32(1)+u32(2);
        else if(op=="s_sub_u32" || op=="v_sub_u32") value(reg(0))=u32(1)-u32(2);
        else if(op=="s_mul_i32" || op=="v_mul_lo_u32") value(reg(0))=u32(1)*u32(2);
        else if(op=="s_cselect_b32") value(reg(0))=scc?u32(1):u32(2);
        else if(op=="v_cvt_f64_u32") write_f64(static_cast<double>(u32(1)));
        else if(op=="v_rcp_f64") write_f64(1.0/f64(1));
        else if(op=="v_mul_f64") write_f64(f64(1)*f64(2));
        else if(op=="v_cvt_u32_f64") value(reg(0))=static_cast<std::uint32_t>(f64(1));
        else if(op=="v_cmpx_ge_u32") exec=u32(1)>=u32(2);
        else if(op=="v_add_u32") { if(exec) value(reg(0))=u32(1)+u32(2); }
        else if(op=="s_mov_b64" && std::get<std::string>(args[0])=="exec" && u32(1)==UINT32_MAX) exec=true;
        else if(op=="v_readfirstlane_b32") value(reg(0))=u32(1);
        else throw std::logic_error("unknown XCC instruction in direct test: "+op);
    }
    return value(xcc.flattened);
}

void check_mapping(const cg::XccRedistribution& route,const cg::XccInputs& inputs,
                   std::uint32_t xcc,std::uint32_t cu,std::span<const std::uint32_t> mapping) {
    std::vector<bool> seen(mapping.size());
    for(std::uint32_t id=0;id<mapping.size();++id) {
        const auto mapped=emulate(route,inputs,id,static_cast<std::uint32_t>(mapping.size()),(cu<<22)|(xcc<<16));
        assert(mapped==mapping[id]);
        assert(!seen.at(mapped));
        seen[mapped]=true;
    }
}
}

int main() {
    const cg::XccInputs inputs{{cg::s(8),"flat"},{cg::s(20),"wgm"},cg::s(22)};
    const cg::XccRegisters registers{cg::s(55),cg::s(56),cg::s(57),cg::s(58),cg::s(59),cg::v(40,4)};
    const auto route=cg::emit_xcc_redistribution(inputs,registers,{"unchanged","cu_block"});
    constexpr std::array identity{0u,1u,2u};
    constexpr std::array no_cu_partial{0u,3u,6u,9u,1u,4u,7u,10u,2u,5u,8u,11u,12u,13u};
    constexpr std::array cu_partial{0u,4u,1u,5u,2u,6u,3u,7u,8u,11u,9u,12u,10u,13u,14u};
    check_mapping(route,inputs,0,0,identity);
    check_mapping(route,inputs,1,0,identity);
    check_mapping(route,inputs,4,0,identity);
    check_mapping(route,inputs,4,0,no_cu_partial);
    check_mapping(route,inputs,2,8,cu_partial);

    auto invalid=registers;
    invalid.temp0=inputs.flattened.reg;
    try {
        (void)cg::emit_xcc_redistribution(inputs,invalid);
        assert(false && "XCC scratch would overwrite the workgroup while still live");
    } catch(const std::invalid_argument&) {
    }
}
