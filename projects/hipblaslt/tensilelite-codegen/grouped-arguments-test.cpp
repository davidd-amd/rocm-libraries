// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {

namespace c=tensilelite::codegen;

using tensilelite::test::instruction_machine;

constexpr c::kernel_entry_bindings entry{
    .argument_base={"mock_base",c::make_scalar_register_operand(c::register_index{8},c::register_count{2})},
    .workgroups={"mock_flat",c::make_scalar_register_operand(c::register_index{10},c::register_count{3})},
    .wgm={"mock_wgm",c::make_scalar_register_operand(c::register_index{13})},
    .stagger={"mock_stagger",c::make_scalar_register_operand(c::register_index{14})},
    .gsu={"mock_gsu",c::make_scalar_register_operand(c::register_index{15})},
    .arg_type={"mock_type",c::make_scalar_register_operand(c::register_index{16})},
    .serial={"mock_serial",c::make_vector_register_operand(c::register_index{0})},
    .gemm_count=c::make_scalar_register_operand(c::register_index{17}),.decoded_type=c::make_scalar_register_operand(c::register_index{18}),.workgroup_count=c::make_scalar_register_operand(c::register_index{19}),.inline_payload=c::make_scalar_register_operand(c::register_index{20},c::register_count{22}),
};
constexpr c::grouped_selection_registers registers{
    c::make_scalar_register_operand(c::register_index{42},c::register_count{2}),c::make_scalar_register_operand(c::register_index{44},c::register_count{4}),c::make_scalar_register_operand(c::register_index{20}),c::make_scalar_register_operand(c::register_index{21}),c::make_scalar_register_operand(c::register_index{22}),c::make_scalar_register_operand(c::register_index{23}),c::make_scalar_register_operand(c::register_index{24}),c::make_scalar_register_operand(c::register_index{25}),c::make_scalar_register_operand(c::register_index{26}),c::make_scalar_register_operand(c::register_index{27}),
};
constexpr c::packed_load_registers destinations{{
    c::make_scalar_register_operand(c::register_index{44}),c::make_scalar_register_operand(c::register_index{45}),c::make_scalar_register_operand(c::register_index{46}),c::make_scalar_register_operand(c::register_index{47}),c::make_scalar_register_operand(c::register_index{56},c::register_count{2}),c::make_scalar_register_operand(c::register_index{58},c::register_count{2}),c::make_scalar_register_operand(c::register_index{68},c::register_count{2}),c::make_scalar_register_operand(c::register_index{66},c::register_count{2}),
    c::make_scalar_register_operand(c::register_index{60},c::register_count{2}),c::make_scalar_register_operand(c::register_index{62},c::register_count{2}),c::make_scalar_register_operand(c::register_index{74},c::register_count{2}),c::make_scalar_register_operand(c::register_index{70},c::register_count{2}),c::make_scalar_register_operand(c::register_index{64}),c::make_scalar_register_operand(c::register_index{65})
}};
constexpr c::grouped_labels labels{
    "select", "external_prefetch", "common_prefetch", "scan", "last", "found",
    "external_load", "loaded", "joined"
};

instruction_machine workload(unsigned prefix,unsigned stride,unsigned global,std::initializer_list<unsigned> widths,
    unsigned arg_type,unsigned split=1) {
    instruction_machine m;
    m.memory.resize((prefix+stride*widths.size())/4);
    for (unsigned i=0;i<prefix/4;++i) m.memory.at(i)=0xbadf1a6; // Not part of the loaded record.
    unsigned record=0;
    for (const auto width:widths) {
        const auto start=(prefix+record*stride)/4;
        for (unsigned i=0;i<stride/4;++i) m.memory[start+i]=record*0x100+i;
        m.memory[start]=width;
        m.memory[start+1]=23;
        m.memory[start+2]=1;
        ++record;
    }
    m.write(entry.argument_base.range,m.base);
    m.write(entry.gemm_count,widths.size());
    m.write(entry.arg_type.range,0x12a00|arg_type);
    m.write(entry.gsu.range,0xa000|split);
    m.write(entry.workgroups.range.part(0),global);
    return m;
}

void check_packed(const c::grouped_selection& selection,const c::routed_arguments& routed, instruction_machine m,
    unsigned index,unsigned local,unsigned record_byte,unsigned width) {
    CAPTURE(index, local, record_byte, width);
    const auto selection_exit=m.execute(selection.instructions);
    REQUIRE(selection_exit.empty());
    REQUIRE((m.read(selection.problem_index)==index && m.read(selection.local_workgroup)==local));
    REQUIRE(m.read(selection.table_base.range)==m.base);
    const auto routed_exit=m.execute(routed.instructions);
    REQUIRE(routed_exit=="loaded");
    REQUIRE((routed.form==c::argument_form::grouped_packed && !routed.pointer_array_offsets));
    REQUIRE(routed.grouped.has_value());
    REQUIRE(routed.grouped->record_stride==124);
    REQUIRE(m.read(routed.grouped->record_displacement)==index*124);
    REQUIRE(m.read(routed.grouped->record_base.range)==m.base+record_byte);
    REQUIRE(m.read(routed.grouped->local_workgroup)==local);
    REQUIRE((m.loads.at(m.loads.size()-2)==std::pair{record_byte+16,64u}));
    REQUIRE((m.loads.back()==std::pair{record_byte+80,8u}));
    const auto& f=routed.fields;
    REQUIRE((m.pending[f.a.first] && m.pending[f.stride_c.first]));
    m.wait();
    const auto marker=index*0x100;
    REQUIRE((m.read(f.m)==width && m.read(f.n)==23 && m.read(f.batch)==1 && m.read(f.k)==marker+3));
    const auto pair=[&](unsigned dword) { return (std::uint64_t(marker+dword+1)<<32)|(marker+dword); };
    REQUIRE((m.read(f.a)==pair(4) && m.read(f.b)==pair(6) && m.read(f.d)==pair(14) && m.read(f.c)==pair(16)));
    REQUIRE((m.read(f.stride_a)==pair(8) && m.read(f.stride_b)==pair(10)));
    REQUIRE((m.read(f.stride_d)==pair(18) && m.read(f.stride_c)==pair(20)));
    REQUIRE((m.read(f.alpha)==marker+12 && m.read(f.beta)==marker+13));
}

template<class call_type> void rejects(call_type call) {
    REQUIRE_THROWS_AS(call(), std::invalid_argument);
}

} // namespace

TEST_CASE("Packed grouped arguments select and load the matching solution", "[grouped][arguments]") {
    // Keep independent argument geometry and register inputs, and use a
    // caller-owned layout whose last field is irrelevant to this emission.
    auto layout=tensilelite::app::k0_packed_record;
    layout.fields.slots.back().argument.name="mock_activation_type";
    const auto selection=c::emit_grouped_selection(entry,{124,228},registers,labels);
    const auto routed=c::emit_grouped_arguments(selection,layout,destinations);
    check_packed(selection,routed,workload(8,124,1,{33,65},1),0,1,8,33);
    check_packed(selection,routed,workload(8,124,2,{33,65},1),1,0,132,65);
    check_packed(selection,routed,workload(8,124,3,{33,65},1),1,1,132,65);
    check_packed(selection,routed,workload(12,124,2,{33,0,65},1),2,0,260,65);
    check_packed(selection,routed,workload(8,124,0,{0,65},1),1,0,132,65);
    check_packed(selection,routed,workload(4,124,2,{65},1),0,2,4,65);
}

TEST_CASE("Grouped selection branches to the external record loader", "[grouped][arguments]") {
    const auto selection=c::emit_grouped_selection(entry,{124,228},registers,labels);
    auto external=workload(0,228,4,{33,65},2,2);
    const auto selection_exit=external.execute(selection.instructions);
    REQUIRE(selection_exit=="external_load");
    REQUIRE((external.read(selection.problem_index)==1 && external.read(selection.local_workgroup)==0));
    REQUIRE(external.read(selection.dimensions.part(0))==65);
    REQUIRE((external.loads==std::vector<std::pair<unsigned,unsigned>>{{0,16},{228,16}}));
}

TEST_CASE("Grouped arguments reject conflicting bindings and invalid layouts", "[grouped][arguments]") {
    const auto selection=c::emit_grouped_selection(entry,{124,228},registers,labels);
    auto layout=tensilelite::app::k0_packed_record;
    layout.fields.slots.back().argument.name="mock_activation_type";
    auto bad_registers=registers;
    bad_registers.route=entry.arg_type.range;
    rejects([&] { (void)c::emit_grouped_selection(entry,{124,228},bad_registers,labels); });
    bad_registers=registers;
    bad_registers.walk_base=c::make_scalar_register_operand(c::register_index{40});
    rejects([&] { (void)c::emit_grouped_selection(entry,{124,228},bad_registers,labels); });
    auto bad_destinations=destinations;
    bad_destinations.fields.b=c::make_scalar_register_operand(c::register_index{47},c::register_count{2});
    rejects([&] { (void)c::emit_grouped_arguments(selection,layout,bad_destinations); });
    auto bad_layout=layout;
    bad_layout.fields.slots[4].offset=20;
    rejects([&] { (void)c::emit_grouped_arguments(selection,bad_layout,destinations); });
    rejects([&] {
        const auto wrong_stride=c::emit_grouped_selection(entry,{128,228},registers,labels);
        (void)c::emit_grouped_arguments(wrong_stride,layout,destinations);
    });
}
