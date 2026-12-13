// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using tensilelite::test::Machine;

struct ExpectedSlot { std::string_view name; unsigned offset, size; };

void check_ordinary_layout() {
    constexpr std::array expected{
        ExpectedSlot{"Gemm info",0,4}, ExpectedSlot{"kernel info0",4,4},
        ExpectedSlot{"kernel info1",8,4}, ExpectedSlot{"numWG",12,4},
        ExpectedSlot{"SizesFree0",16,4}, ExpectedSlot{"SizesFree1",20,4},
        ExpectedSlot{"SizesFree2",24,4}, ExpectedSlot{"SizesSum0",28,4},
        ExpectedSlot{"A",32,8}, ExpectedSlot{"B",40,8},
        ExpectedSlot{"strideA0",48,4}, ExpectedSlot{"strideA1",52,4},
        ExpectedSlot{"strideB0",56,4}, ExpectedSlot{"strideB1",60,4},
        ExpectedSlot{"alpha",64,4}, ExpectedSlot{"beta",68,4}, ExpectedSlot{"D",72,8}, ExpectedSlot{"C",80,8},
        ExpectedSlot{"strideD0",88,4}, ExpectedSlot{"strideD1",92,4},
        ExpectedSlot{"strideC0",96,4}, ExpectedSlot{"strideC1",100,4},
        ExpectedSlot{"AddressScaleAlphaVec",104,8}, ExpectedSlot{"bias",112,8},
        ExpectedSlot{"biasType",120,4}, ExpectedSlot{"StrideBias",124,4},
        ExpectedSlot{"activationAlpha",128,4}, ExpectedSlot{"activationBeta",132,4},
        ExpectedSlot{"activationType",136,4},
        ExpectedSlot{"batchOffsetD",140,8}, ExpectedSlot{"batchOffsetC",148,8},
        ExpectedSlot{"batchOffsetA",156,8}, ExpectedSlot{"batchOffsetB",164,8},
    };
    constexpr auto& layout=app::k0_launch_argument_layout;
    static_assert(layout.slots.size()==expected.size());
    static_assert(layout.segment_bytes==176 && layout.payload_bytes==172 && layout.segment_alignment==8);
    for (std::size_t i=0;i<expected.size();++i) {
        CAPTURE(i, expected[i].name);
        const auto value=layout.slots[i];
        REQUIRE((value.argument.name==expected[i].name && value.offset==expected[i].offset));
        REQUIRE(c::bytes(value.argument.type)==expected[i].size);
    }

    // The four ordinary-only fields are byte offsets, and the ABI keeps
    // their packed widths even where their start addresses are not aligned.
    for (const auto name:{"batchOffsetD","batchOffsetC","batchOffsetA","batchOffsetB"}) {
        CAPTURE(name);
        const auto slot=layout.find(name);
        REQUIRE((slot.argument.type==c::Value::U64 && slot.offset%8==4));
    }
}

void check_external_layout() {
    constexpr auto& layout=app::k0_external_record;
    constexpr auto ranges=layout.epilogue_loads();
    static_assert(layout.record_bytes==228);
    static_assert(ranges[0].offset==144 && ranges[0].bytes==16);
    static_assert(ranges[1].offset==160 && ranges[1].bytes==8);
    static_assert(ranges[2].offset==184 && ranges[2].bytes==8);
    static_assert(ranges[3].offset==192 && ranges[3].bytes==4);
    REQUIRE_NOTHROW(c::validate_external_record_layout(layout));
}

Machine launch(const c::KernelEntryBindings& entry,unsigned workgroup) {
    Machine m;
    m.memory.resize(456/4);
    for (unsigned i=0;i<m.memory.size();++i) m.memory[i]=0x12340000+i;
    m.memory[0]=33; m.memory[1]=25; m.memory[2]=1; m.memory[3]=123;
    m.memory[57]=65; m.memory[58]=31; m.memory[59]=1; m.memory[60]=567;
    m.write(entry.argument_base.range,m.base);
    m.write(entry.gemm_count,2);
    m.write(entry.arg_type.range,0xbf02);
    m.write(entry.gsu.range,0xa001);
    m.write(entry.workgroups.range.part(0),workgroup);
    return m;
}

void check_selected_record(const c::GroupedSelection& selection,const c::RoutedArguments& result,
    unsigned global,unsigned index,unsigned local) {
    CAPTURE(global, index, local);
    auto m=launch(selection.entry,global);
    const auto selection_exit=m.execute(selection.instructions);
    REQUIRE(selection_exit==selection.labels.load_external);
    REQUIRE((m.read(selection.problem_index)==index && m.read(selection.local_workgroup)==local));
    const auto arguments_exit=m.execute(result.instructions);
    REQUIRE(arguments_exit.empty());
    REQUIRE(result.form==c::ArgumentForm::External);
    REQUIRE(result.grouped.has_value());
    REQUIRE_FALSE(result.pointer_array_offsets.has_value());
    const unsigned record=index ? 228 : 0;
    REQUIRE(m.read(result.grouped->record_displacement)==record);
    REQUIRE(result.grouped->record_stride==228);
    REQUIRE(m.read(result.grouped->record_base.range)==m.base+record);
    REQUIRE(m.read(result.grouped->local_workgroup)==local);

    constexpr std::array loaded{
        std::pair{16u,8u},std::pair{24u,8u},std::pair{32u,8u},std::pair{40u,8u},
        std::pair{48u,8u},std::pair{56u,8u},std::pair{64u,8u},std::pair{72u,8u},
        std::pair{80u,4u},std::pair{96u,4u}
    };
    const auto geometry_loads=index+1;
    REQUIRE(m.loads.size()==geometry_loads+loaded.size());
    REQUIRE((m.loads.at(geometry_loads+2)==std::pair{index ? 260u : 32u,8u}));
    for (std::size_t i=0;i<loaded.size();++i) {
        CAPTURE(i);
        REQUIRE((m.loads[geometry_loads+i]==std::pair{record+loaded[i].first,loaded[i].second}));
    }

    const auto& f=result.fields;
    REQUIRE((m.read(f.m)==(index ? 65u : 33u) && m.read(f.n)==(index ? 31u : 25u)));
    REQUIRE((m.read(f.batch)==1 && m.read(f.k)==(index ? 567u : 123u)));
    REQUIRE((m.pending[f.a.first] && m.pending[f.beta.first]));
    m.wait();
    const auto dword=[&](unsigned offset) { return 0x12340000u+(record+offset)/4; };
    const auto pair=[&](unsigned offset) { return (std::uint64_t(dword(offset+4))<<32)|dword(offset); };
    REQUIRE((m.read(f.d)==pair(16) && m.read(f.c)==pair(24) && m.read(f.a)==pair(32) && m.read(f.b)==pair(40)));
    REQUIRE((m.read(f.stride_d)==pair(48) && m.read(f.stride_c)==pair(56)));
    REQUIRE((m.read(f.stride_a)==pair(64) && m.read(f.stride_b)==pair(72)));
    REQUIRE((m.read(f.alpha)==dword(80) && m.read(f.beta)==dword(96)));
}

template<class F> void rejects(F call) {
    REQUIRE_THROWS_AS(call(), std::invalid_argument);
}

} // namespace

TEST_CASE("Ordinary launch argument slots preserve the packed ABI", "[arguments][layout]") {
    check_ordinary_layout();
}

TEST_CASE("External argument layout preserves the epilogue ranges", "[arguments][external]") {
    check_external_layout();
}

TEST_CASE("External arguments load the selected record and reject invalid bindings", "[arguments][external]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto selection=c::emit_grouped_selection(entry.bindings,{124,228},regs.selection,app::k0_grouped_labels);
    auto destinations=app::k0_external_registers(regs.packed.fields);
    destinations.a={"test_A",c::s(70,2)};
    const auto layout=app::k0_external_record;
    SECTION("Selected workgroups load fields from their own record") {
        const auto wired=c::emit_external_arguments(selection,selection.table_base,layout,destinations);
        REQUIRE(wired.fields.a.first==70);
        check_selected_record(selection,wired,1,0,1);
        check_selected_record(selection,wired,2,1,0);
        check_selected_record(selection,wired,3,1,1);
    }

    SECTION("Invalid sizes, field types, and register overlaps are rejected") {
        auto bad_layout=layout;
        bad_layout.record_bytes=196;
        rejects([&] { (void)c::emit_external_arguments(selection,selection.table_base,bad_layout,destinations); });
        bad_layout=layout;
        bad_layout.fields.back().offset=228;
        rejects([&] { c::validate_external_record_layout(bad_layout); });
        bad_layout=layout;
        bad_layout.fields[6].argument.type=c::Value::F32;
        rejects([&] { c::validate_external_record_layout(bad_layout); });
        destinations.a.range=regs.selection.prefetched_dimensions;
        rejects([&] { (void)c::emit_external_arguments(selection,selection.table_base,layout,destinations); });
    }
}
