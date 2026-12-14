// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using tensilelite::test::instruction_machine;

struct expected_slot { std::string_view name; unsigned offset, size; };

void check_ordinary_layout() {
    constexpr std::array expected{
        expected_slot{"Gemm info", 0, 4}, expected_slot{"kernel info0", 4, 4},
        expected_slot{"kernel info1", 8, 4}, expected_slot{"numWG", 12, 4},
        expected_slot{"SizesFree0", 16, 4}, expected_slot{"SizesFree1", 20, 4},
        expected_slot{"SizesFree2", 24, 4}, expected_slot{"SizesSum0", 28, 4},
        expected_slot{"A", 32, 8}, expected_slot{"B", 40, 8},
        expected_slot{"strideA0", 48, 4}, expected_slot{"strideA1", 52, 4},
        expected_slot{"strideB0", 56, 4}, expected_slot{"strideB1", 60, 4},
        expected_slot{"alpha", 64, 4}, expected_slot{"beta", 68, 4}, expected_slot{"D", 72, 8}, expected_slot{"C", 80, 8},
        expected_slot{"strideD0", 88, 4}, expected_slot{"strideD1", 92, 4},
        expected_slot{"strideC0", 96, 4}, expected_slot{"strideC1", 100, 4},
        expected_slot{"AddressScaleAlphaVec", 104, 8}, expected_slot{"bias", 112, 8},
        expected_slot{"biasType", 120, 4}, expected_slot{"StrideBias", 124, 4},
        expected_slot{"activationAlpha", 128, 4}, expected_slot{"activationBeta", 132, 4},
        expected_slot{"activationType", 136, 4},
        expected_slot{"batchOffsetD", 140, 8}, expected_slot{"batchOffsetC", 148, 8},
        expected_slot{"batchOffsetA", 156, 8}, expected_slot{"batchOffsetB", 164, 8},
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
    for (const auto name:{"batchOffsetD", "batchOffsetC", "batchOffsetA", "batchOffsetB"}) {
        CAPTURE(name);
        const auto slot=layout.find(name);
        REQUIRE((slot.argument.type==c::argument_type::u64 && slot.offset%8==4));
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

instruction_machine launch(const c::kernel_entry_bindings& entry, unsigned workgroup) {
    instruction_machine m;
    m.memory.resize(456/4);
    for (unsigned i=0;i<m.memory.size();++i) m.memory[i]=0x12340000+i;
    m.memory[0]=33; m.memory[1]=25; m.memory[2]=1; m.memory[3]=123;
    m.memory[57]=65; m.memory[58]=31; m.memory[59]=1; m.memory[60]=567;
    m.write(entry.argument_base.range, m.base);
    m.write(entry.gemm_count, 2);
    m.write(entry.arg_type.range, 0xbf02);
    m.write(entry.gsu.range, 0xa001);
    m.write(entry.workgroups.range.part(0), workgroup);
    return m;
}

void check_selected_record(const c::grouped_selection& selection, const c::routed_arguments& result,
    unsigned global, unsigned index, unsigned local) {
    CAPTURE(global, index, local);
    auto m=launch(selection.entry, global);
    const auto selection_exit=m.execute(selection.instructions);
    REQUIRE(selection_exit==selection.labels.load_external);
    REQUIRE((m.read(selection.problem_index)==index && m.read(selection.local_workgroup)==local));
    const auto arguments_exit=m.execute(result.instructions);
    REQUIRE(arguments_exit.empty());
    REQUIRE(result.form==c::argument_form::external);
    REQUIRE(result.grouped.has_value());
    REQUIRE_FALSE(result.pointer_array_offsets.has_value());
    const unsigned record=index ? 228 : 0;
    REQUIRE(m.read(result.grouped->record_displacement)==record);
    REQUIRE(result.grouped->record_stride==228);
    REQUIRE(m.read(result.grouped->record_base.range)==m.base+record);
    REQUIRE(m.read(result.grouped->local_workgroup)==local);

    constexpr std::array loaded{
        std::pair{16u, 8u}, std::pair{24u, 8u}, std::pair{32u, 8u}, std::pair{40u, 8u},
        std::pair{48u, 8u}, std::pair{56u, 8u}, std::pair{64u, 8u}, std::pair{72u, 8u},
        std::pair{80u, 4u}, std::pair{96u, 4u}
    };
    const auto geometry_loads=index+1;
    REQUIRE(m.loads.size()==geometry_loads+loaded.size());
    REQUIRE((m.loads.at(geometry_loads+2)==std::pair{index ? 260u : 32u, 8u}));
    for (std::size_t i=0;i<loaded.size();++i) {
        CAPTURE(i);
        REQUIRE((m.loads[geometry_loads+i]==std::pair{record+loaded[i].first, loaded[i].second}));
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

} // namespace

TEST_CASE("Ordinary launch argument slots preserve the packed ABI", "[isolated-unit][arguments][layout]") {
    check_ordinary_layout();
}

TEST_CASE("External argument layout preserves the epilogue ranges", "[isolated-unit][arguments][external]") {
    check_external_layout();
}

TEST_CASE("External arguments load the selected record", "[integration][arguments][external]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto selection=c::emit_grouped_selection(entry.bindings, {124, 228}, regs.selection, app::k0_grouped_labels);
    auto destinations=app::k0_external_registers(regs.packed.fields);
    destinations.a={"test_A", c::make_scalar_register_operand(c::register_index{70}, c::register_count{2})};
    const auto layout=app::k0_external_record;
    const auto wired=c::emit_external_arguments(selection, selection.table_base, layout, destinations);
    REQUIRE(wired.fields.a.first==70);
    check_selected_record(selection, wired, 1, 0, 1);
    check_selected_record(selection, wired, 2, 1, 0);
    check_selected_record(selection, wired, 3, 1, 1);
}

TEST_CASE("External record layout enforces field bounds and hardware load ranges", "[isolated-unit][arguments][external]") {
    using enum c::external_field;
    using Catch::Matchers::Message;
    auto layout=app::k0_external_record;
    const auto field=[&](c::external_field id) -> c::argument_slot& {
        return layout.fields.at(static_cast<unsigned>(id));
    };
    SECTION("The last dword can end at the record boundary") {
        layout.record_bytes=196;
        REQUIRE_NOTHROW(c::validate_external_record_layout(layout));
    }
    SECTION("A field cannot start at the end of the record") {
        field(activation_type).offset=228;
        REQUIRE_THROWS_MATCHES(c::validate_external_record_layout(layout), std::invalid_argument,
            Message("external record field width or bounds"));
    }
    SECTION("A pointer cannot shrink to one dword") {
        field(a).argument.type=c::argument_type::f32;
        REQUIRE_THROWS_MATCHES(c::validate_external_record_layout(layout), std::invalid_argument,
            Message("external record field width or bounds"));
    }
    SECTION("The dimension load must start at byte zero") {
        for (auto& slot:layout.fields) slot.offset+=4;
        REQUIRE_THROWS_MATCHES(c::validate_external_record_layout(layout), std::invalid_argument,
            Message("external dimensions must fill the record prefix"));
    }
    SECTION("An epilogue load cannot span a gap between its two pointers") {
        field(scale_alpha_vec).offset-=4;
        REQUIRE_THROWS_MATCHES(c::validate_external_record_layout(layout), std::invalid_argument,
            Message("external epilogue load ranges"));
    }
}

TEST_CASE("The external loader consumes a preselected record without changing dimensions", "[isolated-unit][arguments][external]") {
    using Catch::Matchers::Message;
    const auto sgpr=[](unsigned first, unsigned width=1) {
        return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
    };
    const c::register_name base{"ExternalRecords", sgpr(0, 2)};
    const c::kernel_entry_bindings entry{
        .argument_base=base, .workgroups={"WorkGroups", sgpr(2, 3)}, .wgm={"Wgm", sgpr(5)},
        .stagger={"Stagger", sgpr(6)}, .gsu={"Gsu", sgpr(7)}, .arg_type={"ArgType", sgpr(8)},
        .serial={"Serial", c::make_vector_register_operand(c::register_index{0})},
        .gemm_count=sgpr(9), .decoded_type=sgpr(10), .workgroup_count=sgpr(11), .inline_payload=sgpr(12, 22)};
    auto layout=app::k0_external_record;
    layout.record_bytes=196; // Host external record stride, with no ordinary batch offsets.
    const c::grouped_selection selection{
        {}, entry, {124, 196}, app::k0_grouped_labels, sgpr(62), sgpr(63), sgpr(36, 4), base};
    c::external_load_registers destinations{
        {"D", sgpr(40, 2)}, {"C", sgpr(42, 2)}, {"A", sgpr(44, 2)}, {"B", sgpr(46, 2)},
        {"StridesD", sgpr(48, 2)}, {"StridesC", sgpr(50, 2)},
        {"StridesA", sgpr(52, 2)}, {"StridesB", sgpr(54, 2)}, {"Alpha", sgpr(56)}, sgpr(57)};

    SECTION("The first and last records retain their address, byte stride and values") {
        const auto index=GENERATE(0u, 1u);
        CAPTURE(index);
        const auto result=c::emit_external_arguments(selection, base, layout, destinations);
        REQUIRE(result.form==c::argument_form::external);
        REQUIRE(result.grouped.has_value());
        REQUIRE_FALSE(result.pointer_array_offsets.has_value());
        REQUIRE(result.grouped->record_stride==196);
        instruction_machine m;
        m.memory.resize(2*196/4);
        const unsigned record=index ? 196 : 0;
        const auto place=[&](unsigned byte, unsigned value) { m.memory.at((record+byte)/4)=value; };
        place(16, 0x11); place(20, 0xd0);
        place(24, 0x22); place(28, 0xc0);
        place(32, 0x33); place(36, 0xa0);
        place(40, 0x44); place(44, 0xb0);
        place(48, 10); place(52, 100);
        place(56, 20); place(60, 200);
        place(64, 30); place(68, 300);
        place(72, 40); place(76, 400);
        place(80, 0x3f800000); place(96, 0x40000000);
        m.write(selection.problem_index, index);
        m.write(selection.local_workgroup, 17);
        m.write(base.range, m.base);
        m.write(selection.dimensions.part(0), 33);
        m.write(selection.dimensions.part(1), 25);
        m.write(selection.dimensions.part(2), 3);
        m.write(selection.dimensions.part(3), 123);

        REQUIRE(m.execute(result.instructions).empty());
        REQUIRE(m.read(result.grouped->record_displacement)==record);
        REQUIRE(m.read(result.grouped->record_base.range)==m.base+record);
        REQUIRE(m.read(result.grouped->local_workgroup)==17);
        const auto& f=result.fields;
        REQUIRE(m.read(f.m)==33);
        REQUIRE(m.read(f.n)==25);
        REQUIRE(m.read(f.batch)==3);
        REQUIRE(m.read(f.k)==123);
        REQUIRE(m.pending[f.alpha.first]==0x3f800000);
        REQUIRE(m.pending[f.beta.first]==0x40000000);
        m.wait();
        REQUIRE(m.read(f.d)==0xd000000011);
        REQUIRE(m.read(f.c)==0xc000000022);
        REQUIRE(m.read(f.a)==0xa000000033);
        REQUIRE(m.read(f.b)==0xb000000044);
        REQUIRE(m.read(f.stride_d)==(std::uint64_t{100}<<32 | 10));
        REQUIRE(m.read(f.stride_c)==(std::uint64_t{200}<<32 | 20));
        REQUIRE(m.read(f.stride_a)==(std::uint64_t{300}<<32 | 30));
        REQUIRE(m.read(f.stride_b)==(std::uint64_t{400}<<32 | 40));
    }
    SECTION("A layout for another stride cannot silently misaddress the next record") {
        REQUIRE_THROWS_MATCHES(c::emit_external_arguments(selection, base, app::k0_external_record, destinations),
            std::invalid_argument, Message("external loader stride must agree with selection"));
    }
    SECTION("A loaded pointer cannot overwrite live dimensions") {
        destinations.a.range=sgpr(selection.dimensions.first, 2);
        REQUIRE_THROWS_MATCHES(c::emit_external_arguments(selection, base, layout, destinations),
            std::invalid_argument, Message("grouped scalar roles overlap"));
    }
    SECTION("Beta cannot overwrite another loaded field") {
        destinations.beta=destinations.alpha.range;
        REQUIRE_THROWS_MATCHES(c::emit_external_arguments(selection, base, layout, destinations),
            std::invalid_argument, Message("grouped scalar roles overlap"));
    }
}
