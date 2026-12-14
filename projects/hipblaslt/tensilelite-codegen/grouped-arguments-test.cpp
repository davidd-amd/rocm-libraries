// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <algorithm>
#include <array>

namespace {

namespace c=tensilelite::codegen;

using tensilelite::test::instruction_machine;

constexpr c::kernel_entry_bindings entry{
    .argument_base={"mock_base", c::make_scalar_register_operand(c::register_index{8}, c::register_count{2})},
    .workgroups={"mock_flat", c::make_scalar_register_operand(c::register_index{10}, c::register_count{3})},
    .wgm={"mock_wgm", c::make_scalar_register_operand(c::register_index{13})},
    .stagger={"mock_stagger", c::make_scalar_register_operand(c::register_index{14})},
    .gsu={"mock_gsu", c::make_scalar_register_operand(c::register_index{15})},
    .arg_type={"mock_type", c::make_scalar_register_operand(c::register_index{16})},
    .serial={"mock_serial", c::make_vector_register_operand(c::register_index{0})},
    .gemm_count=c::make_scalar_register_operand(c::register_index{17}), .decoded_type=c::make_scalar_register_operand(c::register_index{18}), .workgroup_count=c::make_scalar_register_operand(c::register_index{19}), .inline_payload=c::make_scalar_register_operand(c::register_index{20}, c::register_count{22}),
};
constexpr c::grouped_selection_registers registers{
    c::make_scalar_register_operand(c::register_index{42}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{44}, c::register_count{4}), c::make_scalar_register_operand(c::register_index{20}), c::make_scalar_register_operand(c::register_index{21}), c::make_scalar_register_operand(c::register_index{22}), c::make_scalar_register_operand(c::register_index{23}), c::make_scalar_register_operand(c::register_index{24}), c::make_scalar_register_operand(c::register_index{25}), c::make_scalar_register_operand(c::register_index{26}), c::make_scalar_register_operand(c::register_index{27}),
};
constexpr c::packed_load_registers destinations{{
    c::make_scalar_register_operand(c::register_index{44}), c::make_scalar_register_operand(c::register_index{45}), c::make_scalar_register_operand(c::register_index{46}), c::make_scalar_register_operand(c::register_index{47}), c::make_scalar_register_operand(c::register_index{56}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{58}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{68}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{66}, c::register_count{2}),
    c::make_scalar_register_operand(c::register_index{60}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{62}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{74}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{70}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{64}), c::make_scalar_register_operand(c::register_index{65})
}};
constexpr c::grouped_labels labels{
    "select", "external_prefetch", "common_prefetch", "scan", "last", "found",
    "external_load", "loaded", "joined"
};

// The isolated packed loader tests supply the bindings it receives after
// selection, without calling or interpreting the selection emitter.
c::grouped_selection selected_problem(unsigned packed_stride=124) {
    return {.instructions={}, .entry=entry, .strides={packed_stride, 228}, .labels=labels,
        .problem_index=registers.walk_base.part(1), .local_workgroup=entry.workgroups.range.part(0),
        .dimensions=registers.prefetched_dimensions, .table_base=entry.argument_base};
}

instruction_machine workload(unsigned prefix, unsigned stride, unsigned global, std::initializer_list<unsigned> widths,
    unsigned arg_type, unsigned split=1) {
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
    m.write(entry.argument_base.range, m.base);
    m.write(entry.gemm_count, widths.size());
    m.write(entry.arg_type.range, 0x12a00|arg_type);
    m.write(entry.gsu.range, 0xa000|split);
    m.write(entry.workgroups.range.part(0), global);
    return m;
}

void check_packed(const c::grouped_selection& selection, const c::routed_arguments& routed, instruction_machine m,
    unsigned index, unsigned local, unsigned record_byte, unsigned width) {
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
    REQUIRE((m.loads.at(m.loads.size()-2)==std::pair{record_byte+16, 64u}));
    REQUIRE((m.loads.back()==std::pair{record_byte+80, 8u}));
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

TEST_CASE("Packed grouped arguments select and load the matching solution", "[integration][grouped][arguments]") {
    // Keep independent argument geometry and register inputs, and use a
    // caller-owned layout whose last field is irrelevant to this emission.
    auto layout=tensilelite::app::k0_packed_record;
    layout.fields.slots.back().argument.name="mock_activation_type";
    const auto selection=c::emit_grouped_selection(entry, {124, 228}, registers, labels);
    const auto routed=c::emit_grouped_arguments(selection, layout, destinations);
    check_packed(selection, routed, workload(8, 124, 1, {33, 65}, 1), 0, 1, 8, 33);
    check_packed(selection, routed, workload(8, 124, 2, {33, 65}, 1), 1, 0, 132, 65);
    check_packed(selection, routed, workload(8, 124, 3, {33, 65}, 1), 1, 1, 132, 65);
    check_packed(selection, routed, workload(12, 124, 2, {33, 0, 65}, 1), 2, 0, 260, 65);
    check_packed(selection, routed, workload(8, 124, 0, {0, 65}, 1), 1, 0, 132, 65);
    check_packed(selection, routed, workload(4, 124, 2, {65}, 1), 0, 2, 4, 65);
}

TEST_CASE("Grouped selection branches to the external record loader", "[isolated-unit][grouped][arguments]") {
    const auto selection=c::emit_grouped_selection(entry, {124, 228}, registers, labels);
    auto external=workload(0, 228, 4, {33, 65}, 2, 2);
    const auto selection_exit=external.execute(selection.instructions);
    REQUIRE(selection_exit=="external_load");
    REQUIRE((external.read(selection.problem_index)==1 && external.read(selection.local_workgroup)==0));
    REQUIRE(external.read(selection.dimensions.part(0))==65);
    REQUIRE((external.loads==std::vector<std::pair<unsigned, unsigned>>{{0, 16}, {228, 16}}));
}

TEST_CASE("Grouped selection counts exact and partial tiles at record boundaries", "[isolated-unit][grouped][arguments]") {
    // A 16-byte record is the minimum accepted by the selection stage, which
    // reads just the four dimension words. The load stage has its own layout.
    constexpr unsigned stride=16;
    constexpr unsigned prefix=12;
    const auto selection=c::emit_grouped_selection(entry, {stride, 228}, registers, labels, {16, 32});
    const auto check_selection=[&](unsigned flat, unsigned index, unsigned local,
                                   std::vector<std::pair<unsigned, unsigned>> expected_loads) {
        auto machine=workload(prefix, stride, flat, {16, 17, 3}, 1, 3);
        // The first record has one exact tile, two batches and three splits
        // (six groups). The second takes four tiles and three splits (12).
        machine.memory.at((prefix+4)/4)=32;
        machine.memory.at((prefix+8)/4)=2;
        machine.memory.at((prefix+stride+4)/4)=33;
        REQUIRE(machine.execute(selection.instructions).empty());
        CHECK(machine.read(selection.problem_index)==index);
        CHECK(machine.read(selection.local_workgroup)==local);
        CHECK(machine.loads==expected_loads);
    };

    SECTION("The sixth workgroup is still in the first record") {
        check_selection(5, 0, 5, {{12, 16}});
    }
    SECTION("The twelfth workgroup of the partial rectangle is still in the second record") {
        check_selection(17, 1, 11, {{12, 16}, {28, 16}});
    }
    SECTION("The next workgroup starts the third record at local zero") {
        check_selection(18, 2, 0, {{12, 16}, {28, 16}, {44, 16}});
    }
}

TEST_CASE("Scalar grouped search ends surplus workgroups before reading a selected argument record",
          "[isolated-unit][grouped][arguments]") {
    constexpr c::grouped_strides strides{124, 228};
    constexpr c::grouped_scalar_selection_policy policy{c::argument_type_bit_layout::internal_flags, "has_tile"};
    const auto selection = c::emit_grouped_selection(entry, strides, registers, labels, {32, 32}, policy);

    SECTION("The last tile of a single packed record still selects the record") {
        auto machine = workload(4, strides.packed, 1, {33}, 1);
        CHECK(machine.execute(selection.instructions).empty());
        CHECK(machine.read(selection.local_workgroup) == 1);
        CHECK(machine.read(selection.problem_index) == 0);
    }
    SECTION("The last tile of the last external record still takes the external route") {
        auto machine = workload(0, strides.external, 4, {33, 65}, 2);
        CHECK(machine.execute(selection.instructions) == "external_load");
        CHECK(machine.read(selection.local_workgroup) == 2);
        CHECK(machine.read(selection.problem_index) == 1);
    }
    SECTION("A surplus workgroup takes the exit on either side of the single record fast path") {
        const bool single = GENERATE(true, false);
        auto machine = single ? workload(4, strides.packed, 2, {33}, 1)
                              : workload(0, strides.external, 5, {33, 65}, 2);
        CHECK(machine.execute(selection.instructions) == "s_endpgm");
        REQUIRE(machine.loads.size() == (single ? 1 : 2));
        CHECK(machine.loads.back() == std::pair{single ? 4u : strides.external, 16u});
    }
}

TEST_CASE("Scalar surplus exits cannot reuse routing labels", "[isolated-unit][grouped][arguments]") {
    const auto guard = GENERATE(std::string_view{}, labels.load_external);
    const c::grouped_scalar_selection_policy invalid{c::argument_type_bit_layout::internal_flags, guard};
    REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 228}, registers, labels, {32, 32}, invalid),
        std::invalid_argument, Catch::Matchers::Message("grouped surplus guard label must be nonempty and distinct"));
}

TEST_CASE("Grouped selection rejects layouts that cannot safely walk dimension records", "[isolated-unit][grouped][arguments]") {
    using Catch::Matchers::Message;

    SECTION("The record stride cannot stop before the fourth dimension word") {
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {12, 228}, registers, labels), std::invalid_argument,
            Message("grouped record stride"));
    }
    SECTION("The external record stride must keep scalar loads dword aligned") {
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 18}, registers, labels), std::invalid_argument,
            Message("grouped record stride"));
    }
    SECTION("A zero macro tile cannot supply a valid shift width") {
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 228}, registers, labels, {0, 32}), std::invalid_argument,
            Message("grouped scan requires power-of-two macro tiles"));
    }
    SECTION("A non-power-of-two macro tile cannot use the shift-based tile count") {
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 228}, registers, labels, {16, 24}), std::invalid_argument,
            Message("grouped scan requires power-of-two macro tiles"));
    }
    SECTION("The four-SGPR dimension load requires a four-aligned binding") {
        auto invalid=registers;
        invalid.prefetched_dimensions=c::make_scalar_register_operand(c::register_index{45}, c::register_count{4});
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 228}, invalid, labels), std::invalid_argument,
            Message("grouped register range alignment"));
    }
    SECTION("The dimension loop and external loader cannot share a label") {
        auto invalid=labels;
        invalid.load_external=invalid.loop;
        REQUIRE_THROWS_MATCHES(c::emit_grouped_selection(entry, {124, 228}, registers, invalid), std::invalid_argument,
            Message("grouped route labels must be nonempty and distinct"));
    }
}

TEST_CASE("Packed grouped loader addresses unpadded records across the low address word boundary", "[isolated-unit][grouped][arguments]") {
    const auto selection=selected_problem();
    const auto loaded=c::emit_grouped_arguments(selection, tensilelite::app::k0_packed_record, destinations);
    REQUIRE(loaded.grouped.has_value());
    CHECK(loaded.grouped->record_stride==124);
    const auto check_address=[&](std::uint64_t table_base, unsigned index, unsigned expected_displacement,
                                 std::uint64_t expected_record, unsigned expected_byte) {
        CAPTURE(table_base, index);
        instruction_machine machine;
        machine.write(selection.table_base.range, table_base);
        machine.write(selection.entry.gemm_count, 2);
        machine.write(selection.problem_index, index);
        machine.write(selection.dimensions.part(0), 25);
        machine.memory.resize((expected_byte+88)/4);
        machine.memory.at((expected_byte+16)/4)=0x01234567;
        machine.memory.at((expected_byte+20)/4)=0x89abcdef;
        machine.memory.at((expected_byte+80)/4)=13;
        machine.memory.at((expected_byte+84)/4)=19;

        REQUIRE(machine.execute(loaded.instructions)=="loaded");
        CHECK(machine.read(selection.table_base.range)==expected_record);
        CHECK(machine.read(selection.problem_index)==expected_displacement);
        CHECK(machine.read(selection.dimensions.part(0))==25);
        CHECK((machine.loads==std::vector<std::pair<unsigned, unsigned>>{{expected_byte+16, 64}, {expected_byte+80, 8}}));
        machine.wait();
        CHECK(machine.read(loaded.fields.a)==0x89abcdef01234567ull);
        CHECK(machine.read(loaded.fields.stride_c)==0x000000130000000dull);
    };

    SECTION("An ordinary second-record address keeps the upper word unchanged") {
        check_address(0x200000010ull, 1, 124, 0x200000094ull, 156);
    }
    SECTION("Adding the eight-byte workgroup table prefix carries into the upper word") {
        check_address(0x1fffffff8ull, 0, 0, 0x200000000ull, 8);
    }
    SECTION("Adding the second record's 124-byte displacement carries after an in-range prefix add") {
        check_address(0x1fffffff4ull, 1, 124, 0x200000078ull, 128);
    }
}

TEST_CASE("Packed grouped loader rejects incompatible record geometry and register windows", "[isolated-unit][grouped][arguments]") {
    using Catch::Matchers::Message;
    const auto selection=selected_problem();
    const auto& layout=tensilelite::app::k0_packed_record;

    SECTION("The loader and selector must use the same record stride") {
        const auto different_stride=selected_problem(128);
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(different_stride, layout, destinations),
            std::invalid_argument, Message("packed loader stride must agree with selection"));
    }
    SECTION("Contiguous dimension words still need their ABI order") {
        auto invalid=layout;
        std::swap(invalid.fields.slots[0].argument, invalid.fields.slots[1].argument);
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selection, invalid, destinations), std::invalid_argument,
            Message("grouped dimensions must occupy the record prefix"));
    }
    SECTION("A one-dword field cannot replace the A pointer in the wide load") {
        std::array<c::launch_argument, 25> fields{};
        std::transform(layout.fields.slots.begin(), layout.fields.slots.end(), fields.begin(), [](const auto& slot) {
            auto argument=slot.argument;
            if (argument.name=="A") argument.type=c::argument_type::u32;
            return argument;
        });
        const c::packed_record_layout invalid{c::make_packed_launch_argument_layout(fields)};
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selected_problem(120), invalid, destinations), std::invalid_argument,
            Message("packed fields must fit the two contiguous load ranges"));
    }
    SECTION("A dimension cannot be rebound away from the selected record's dimension words") {
        auto invalid=destinations;
        invalid.fields.m=c::make_scalar_register_operand(c::register_index{76});
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selection, layout, invalid), std::invalid_argument,
            Message("packed destination is not in its load range"));
    }
    SECTION("The sixteen-word load must start on a four-word boundary") {
        auto invalid=destinations;
        invalid.fields.a=c::make_scalar_register_operand(c::register_index{58}, c::register_count{2});
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selection, layout, invalid), std::invalid_argument,
            Message("packed load alignment"));
    }
    SECTION("The contiguous wide load cannot extend past the register bank") {
        auto invalid=destinations;
        invalid.fields.a=c::make_scalar_register_operand(c::register_index{116}, c::register_count{2});
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selection, layout, invalid), std::invalid_argument,
            Message("prototype register bound"));
    }
    SECTION("The trailing stride pair cannot overwrite a wide-load pointer") {
        auto invalid=destinations;
        invalid.fields.stride_c=destinations.fields.b;
        REQUIRE_THROWS_MATCHES(c::emit_grouped_arguments(selection, layout, invalid), std::invalid_argument,
            Message("grouped scalar roles overlap"));
    }
}

TEST_CASE("The grouped route join preserves the caller label", "[isolated-unit][grouped][arguments]") {
    auto renamed=labels;
    renamed.route_join="join_after_grouped_routes";
    const auto join=c::emit_grouped_route_join(renamed);
    REQUIRE(join.sections.size()==1);
    const auto* target=std::get_if<c::reference_label>(&join.sections.front());
    REQUIRE(target);
    REQUIRE(target->name=="join_after_grouped_routes");
}

TEST_CASE("Grouped arguments reject conflicting bindings and invalid layouts", "[integration][grouped][arguments]") {
    const auto selection=c::emit_grouped_selection(entry, {124, 228}, registers, labels);
    auto layout=tensilelite::app::k0_packed_record;
    layout.fields.slots.back().argument.name="mock_activation_type";
    auto bad_registers=registers;
    bad_registers.route=entry.arg_type.range;
    rejects([&] { (void)c::emit_grouped_selection(entry, {124, 228}, bad_registers, labels); });
    bad_registers=registers;
    bad_registers.walk_base=c::make_scalar_register_operand(c::register_index{40});
    rejects([&] { (void)c::emit_grouped_selection(entry, {124, 228}, bad_registers, labels); });
    auto bad_destinations=destinations;
    bad_destinations.fields.b=c::make_scalar_register_operand(c::register_index{47}, c::register_count{2});
    rejects([&] { (void)c::emit_grouped_arguments(selection, layout, bad_destinations); });
    auto bad_layout=layout;
    bad_layout.fields.slots[4].offset=20;
    rejects([&] { (void)c::emit_grouped_arguments(selection, bad_layout, destinations); });
    rejects([&] {
        const auto wrong_stride=c::emit_grouped_selection(entry, {128, 228}, registers, labels);
        (void)c::emit_grouped_arguments(wrong_stride, layout, destinations);
    });
}
