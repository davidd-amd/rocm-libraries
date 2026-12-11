// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "launch-grid.hpp"

#include <bit>
#include <cassert>
#include <optional>

namespace cg=tensilelite::codegen;
namespace {

constexpr cg::GridInputs inputs{{cg::s(2),"flat"},{cg::s(13),"x_count"},{cg::s(21),"y_count"},
                                {cg::s(46),"gsu_config"}};
constexpr cg::GridDecodeRegisters registers{{cg::s(3),"output_y"},{cg::s(4),"output_batch"},
                                            cg::s(18),cg::s(19),cg::v(20),cg::v(21)};
using Grid=std::array<std::uint32_t,3>;

enum class BatchBoundaryAdjustment { Preserve, Omit };

std::optional<Grid> evaluate(const cg::RawGrid& program,unsigned flattened,unsigned tile_x,
    unsigned tile_y,unsigned split_config,unsigned batch_limit,
    BatchBoundaryAdjustment adjustment=BatchBoundaryAdjustment::Preserve) {
    std::array<std::uint32_t,cg::kPrototypeRegisterBound> scalar{},vector{};
    const auto slot=[&](const cg::Operand& op)->std::uint32_t& {
        const auto reg=std::get<cg::Reg>(op);
        assert(reg.width==1);
        return (reg.bank==cg::Bank::Scalar?scalar:vector).at(reg.first);
    };
    const auto value=[&](const cg::Operand& op) {
        if(const auto* imm=std::get_if<std::int64_t>(&op)) return static_cast<std::uint32_t>(*imm);
        return slot(op);
    };
    scalar[inputs.flattened.reg.first]=flattened;
    scalar[inputs.tiles_x.reg.first]=tile_x;
    scalar[inputs.tiles_y.reg.first]=tile_y;
    scalar[inputs.split_config.reg.first]=split_config;
    scalar[26]=batch_limit;
    bool execute=true,condition=false;
    bool saw_batch_subtraction=false;
    const auto& nodes=program.instructions.instructions.nodes();
    for(std::size_t index=0;index<nodes.size();++index) {
        const auto* instruction=std::get_if<cg::Instruction>(&nodes[index]);
        if(!instruction) continue;
        const auto& op=instruction->opcode;
        const auto& arg=instruction->operands;
        if(op=="s_branch") break;
        if(op=="s_endpgm") return {};
        if(op=="s_cbranch_scc0") {
            if(condition) continue;
            const auto target=std::get<std::string>(arg[0]);
            while(++index<nodes.size()) {
                const auto* label=std::get_if<cg::Label>(&nodes[index]);
                if(label && label->name==target) break;
            }
            assert(index<nodes.size());
        } else if(op=="s_cmp_ge_u32") condition=value(arg[0])>=value(arg[1]);
        else if(op=="s_mov_b64") execute=true;
        else if(op=="s_mov_b32" || op=="v_readfirstlane_b32") slot(arg[0])=value(arg[1]);
        else if(op=="s_mul_i32") slot(arg[0])=value(arg[1])*value(arg[2]);
        else if(op=="s_and_b32") slot(arg[0])=value(arg[1])&value(arg[2]);
        else if(op=="s_sub_u32") {
            const bool batch_subtraction=!saw_batch_subtraction;
            saw_batch_subtraction=true;
            if(!(batch_subtraction && adjustment==BatchBoundaryAdjustment::Omit))
                slot(arg[0])=value(arg[1])-value(arg[2]);
        }
        else if(execute) {
            if(op=="v_cvt_f32_u32") slot(arg[0])=std::bit_cast<std::uint32_t>(float(value(arg[1])));
            else if(op=="v_rcp_iflag_f32")
                slot(arg[0])=std::bit_cast<std::uint32_t>(1.0f/std::bit_cast<float>(value(arg[1])));
            else if(op=="v_mul_f32")
                slot(arg[0])=std::bit_cast<std::uint32_t>(std::bit_cast<float>(value(arg[1]))*
                                                        std::bit_cast<float>(value(arg[2])));
            else if(op=="v_cvt_u32_f32") slot(arg[0])=static_cast<std::uint32_t>(std::bit_cast<float>(value(arg[1])));
            else if(op=="v_mul_u32_u24") slot(arg[0])=(value(arg[1])&0xffffff)*(value(arg[2])&0xffffff);
            else if(op=="v_sub_u32") slot(arg[0])=value(arg[1])-value(arg[2]);
            else if(op=="v_add_u32") slot(arg[0])=value(arg[1])+value(arg[2]);
            else if(op=="v_cmpx_eq_u32") execute=value(arg[1])==value(arg[2]);
            else if(op=="v_cmpx_gt_u32") execute=value(arg[1])>value(arg[2]);
            else throw std::logic_error("unmodeled launch-grid instruction");
        }
    }
    assert(saw_batch_subtraction);
    assert(scalar[program.masked_split_count.first]==(split_config&0xfff));
    return Grid{scalar[program.raw_x.first],scalar[program.raw_y.first],scalar[program.batch.first]};
}

void check_behavior() {
    const auto ordinary=cg::emit_grid_decode(inputs,registers,cg::OrdinaryGridExit{"route_join"});
    const auto grouped=cg::emit_grid_decode(inputs,registers,
        cg::GroupedGridExit{{cg::s(26),cg::ReferenceRegister{"dims",2}},"stop","continue"});
    struct Case { unsigned flattened,split; Grid expected; };
    const std::array cases{Case{7,2,{1,3,0}},Case{11,2,{1,5,0}},Case{12,2,{0,0,1}},Case{7,1,{1,0,1}}};
    for(const auto& c:cases) {
        assert(evaluate(ordinary,c.flattened,2,3,c.split,2)==c.expected);
        assert(evaluate(grouped,c.flattened,2,3,c.split|0x4000,2)==c.expected);
    }
    assert(!evaluate(grouped,12,2,3,2,1));

    // Omitting the first scalar subtraction leaves all six Y rows of batch zero in batch one's input.
    constexpr Grid batch_boundary{0,0,1};
    constexpr Grid missing_adjustment{0,6,1};
    assert(evaluate(ordinary,12,2,3,2,2)==batch_boundary);
    assert(evaluate(ordinary,12,2,3,2,2,BatchBoundaryAdjustment::Omit)==missing_adjustment);
    assert(evaluate(grouped,12,2,3,2,2,BatchBoundaryAdjustment::Omit)==missing_adjustment);

    // A 33x65 matrix still occupies a 2x3 grid with 32x32 tiles.
    std::array<bool,24> visited{};
    for(unsigned index=0;index<visited.size();++index) {
        const auto grid=evaluate(grouped,index,2,3,2,2).value();
        const auto flat=12*grid[2]+2*grid[1]+grid[0];
        assert(grid[0]<2 && grid[1]<6 && grid[2]<2 && flat==index && !visited.at(flat));
        visited.at(flat)=true;
    }
    for(bool tile:visited) assert(tile);
}

void check_bindings() {
    const auto rejects=[](auto make) {
        try {
            make();
            assert(false && "invalid grid bindings were accepted");
        } catch(const std::invalid_argument&) {}
    };
    auto wrong=registers;
    wrong.scalar_temp=inputs.flattened.reg;
    rejects([&]{cg::emit_grid_decode(inputs,wrong,cg::OrdinaryGridExit{"join"});});
    wrong=registers;
    wrong.vector_remainder=wrong.vector_quotient;
    rejects([&]{cg::emit_grid_decode(inputs,wrong,cg::OrdinaryGridExit{"join"});});
    rejects([&]{cg::emit_grid_decode(inputs,registers,cg::GroupedGridExit{{cg::v(26)},"stop","continue"});});

    const auto grid=cg::emit_grid_decode(inputs,registers,cg::OrdinaryGridExit{"join"});
    std::array aliases{cg::ReferenceAlias{"flat",cg::s(2)},cg::ReferenceAlias{"x_count",cg::s(13)},
                       cg::ReferenceAlias{"y_count",cg::s(21)},cg::ReferenceAlias{"gsu_config",cg::s(46)},
                       cg::ReferenceAlias{"output_y",cg::s(3)},cg::ReferenceAlias{"output_batch",cg::s(4)}};
    std::ostringstream text;
    cg::render_reference_program(text,grid.instructions,aliases);
    assert(text.str().find("v_cvt_f32_u32 v20, s[x_count]")!=std::string::npos);
    aliases[1].value=cg::s(22);
    rejects([&]{cg::render_reference_program(text,grid.instructions,aliases);});
}

}

int main() {
    check_behavior();
    check_bindings();
}
