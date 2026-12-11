// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped.hpp"

#include <cassert>
#include <iostream>

namespace codegen=tensilelite::codegen;
namespace {
constexpr auto reference_layout=codegen::k0::grouped_layout;
constexpr codegen::GroupedSelectionRegisters scratch{
    codegen::s(16),codegen::s(14),codegen::s(15),codegen::s(24,4),codegen::s(48,2),
    codegen::s(54),codegen::s(55),codegen::s(52),codegen::s(53),codegen::s(50)};
constexpr codegen::PackedLoadRegisters output_regs{codegen::s(24,4),codegen::s(28,16),codegen::s(44,2)};

static_assert((reference_layout.validate(),reference_layout.size==124));
static_assert(reference_layout.first_load_offset+16*4==reference_layout.second_load_offset);

void check_layout() {
    const std::array groups{2u,3u};
    const auto first=codegen::select_grouped_record(groups,1,reference_layout).value();
    const auto boundary=codegen::select_grouped_record(groups,2,reference_layout).value();
    const auto next=codegen::select_grouped_record(groups,3,reference_layout).value();
    assert(first.index==0 && first.local_workgroup==1 && first.byte_offset==8);
    assert(boundary.index==1 && boundary.local_workgroup==0 && boundary.byte_offset==132);
    assert(next.index==1 && next.local_workgroup==1 && next.byte_offset==132);
    assert(!codegen::select_grouped_record(groups,5,reference_layout));
    assert(!codegen::select_grouped_record({},0,reference_layout));
    const std::array with_empty_group{0u,3u};
    assert(codegen::select_grouped_record(with_empty_group,0,reference_layout)->index==1);

    try {
        codegen::PackedRecordLayout{124,4,16,76}.validate();
        assert(false);
    } catch(const std::invalid_argument&) {
    }
}

void check_primitives() {
    const codegen::PackedRecordLayout mock_layout{136,4,24,96};
    const codegen::LaunchHeaderBindings mock_header{codegen::s(23),codegen::s(7),codegen::s(47)};
    const auto names=codegen::GroupedRouteNames{"mock", "external", "stride_join", "single", "loop",
        "found", "read_external", "loaded", "done", "base", "workgroup", "type", "split"};
    const auto selection=codegen::emit_grouped_selection(mock_header,codegen::s(4),
        codegen::s(0,2),scratch,mock_layout,232,names);
    assert(selection.problem_index.first==49 && selection.local_workgroup.first==4);
    const auto loads=codegen::emit_grouped_arguments(selection,mock_layout,output_regs,names);
    assert(loads.route==codegen::ArgumentRoute::GroupedPacked);
    assert(!loads.batch_byte_offsets && !loads.live_problem_index);
    assert(loads.fields.a.first==28 && loads.fields.a.width==2);
    assert(loads.fields.alpha.first==36 && loads.fields.beta.first==37);
    assert(loads.fields.c.first==40 && loads.fields.stride_c1.first==45);
    const auto& nodes=loads.instructions.instructions.nodes();
    const auto& wide=std::get<codegen::Instruction>(nodes.at(5));
    const auto& pair=std::get<codegen::Instruction>(nodes.at(6));
    assert(wide.opcode=="s_load_dwordx16" && pair.opcode=="s_load_dwordx2");
    assert(std::get<std::int64_t>(wide.operands.at(2))==24);
    assert(std::get<std::int64_t>(pair.operands.at(2))==96);
    assert(std::get<codegen::Reg>(wide.operands.at(1)).first==selection.table_base.first);

    auto invalid=scratch;
    invalid.ordinal=mock_header.group_count;
    try {
        codegen::emit_grouped_selection(mock_header,codegen::s(4),codegen::s(0,2),invalid,mock_layout,232,names);
        assert(false);
    } catch(const std::invalid_argument&) {
    }
}

void generate_reference_probe() {
    const auto entry=codegen::emit_kernel_entry(codegen::k0::entry_inputs(),codegen::k0::entry_registers);
    const auto names=codegen::k0::grouped_names();
    const auto route=codegen::k0::emit_grouped_route(entry.bindings);
    const std::array<codegen::ReferenceAlias,4> aliases{{
        {names.table_base,entry.bindings.kernarg}, {names.workgroup,entry.bindings.workgroups},
        {names.argument_type,entry.bindings.argument_type}, {names.split_config,entry.bindings.split_config}}};
    std::cout<<".text\n";
    codegen::render_reference_aliases(std::cout,aliases);
    codegen::render_reference_program(std::cout,route.selected.instructions,aliases);
    codegen::render_reference_program(std::cout,route.packed_arguments.instructions,aliases);
    std::cout<<names.external_load<<":\n"<<names.loaded<<":\n";
    codegen::render_reference_program(std::cout,route.packed_arguments.join,aliases);
    std::cout<<"s_endpgm\n";
}
}

int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--probe") {
        generate_reference_probe();
        return !std::cout.good();
    }
    if(argc!=1) return 2;
    check_layout();
    check_primitives();
}
