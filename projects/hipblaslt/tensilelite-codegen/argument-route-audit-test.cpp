// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "app/k0-external-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using tensilelite::test::instruction_machine;

void ordinary(const c::kernel_entry_bindings& entry) {
    using c::argument_form;
    constexpr auto a=app::k0_launch_argument_layout.find("A");
    constexpr auto offset_c=app::k0_launch_argument_layout.find("batchOffsetC");
    static_assert(a.offset==32 && offset_c.offset==148);
    const auto flat=app::k0_ordinary_routed_arguments(entry, argument_form::inline_arguments);
    const auto pointers=app::k0_ordinary_routed_arguments(entry, argument_form::pointer_array);
    REQUIRE((flat.form==argument_form::inline_arguments && !flat.grouped && !flat.pointer_array_offsets));
    REQUIRE((pointers.form==argument_form::pointer_array && !pointers.grouped && pointers.pointer_array_offsets));
    REQUIRE((flat.fields.a.first==28 && pointers.fields.a.first==28));
    const auto& offsets=*pointers.pointer_array_offsets;
    REQUIRE((offsets.argument_base.range.first==0 && offsets.c.offset==132));
    REQUIRE((offsets.d.offset==124 && offsets.a.offset==140 && offsets.b.offset==148));

    auto payload_a=a;
    payload_a.offset=16;
    const std::array loads{c::argument_load{payload_a, c::make_scalar_register_operand(c::register_index{28}, c::register_count{2})}, c::argument_load{offsets.c, c::make_scalar_register_operand(c::register_index{72}, c::register_count{2})}};
    c::kernel_assembly instructions;
    instructions.sections.emplace_back(c::reference_instructions{c::inline_arguments(loads, c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{75})), {}});
    instruction_machine memory;
    memory.memory.resize(172/4);
    memory.memory[8]=0x400000;
    memory.memory[9]=0x1;
    memory.memory[37]=0x94;
    memory.memory[38]=0x2;
    memory.write(c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}), memory.base+16);
    REQUIRE(memory.execute(instructions).empty());
    REQUIRE((memory.read(c::make_scalar_register_operand(c::register_index{28}, c::register_count{2}))==0x100400000ULL && memory.read(c::make_scalar_register_operand(c::register_index{72}, c::register_count{2}))==0x200000094ULL));
    REQUIRE(memory.read(c::make_scalar_register_operand(c::register_index{75}))==1);
    REQUIRE((memory.loads==std::vector<std::pair<unsigned, unsigned>>{{32, 8}, {148, 8}}));
}

void grouped(const c::kernel_entry_bindings& entry) {
    const auto regs=app::resolve_k0_grouped_registers(entry);
    const auto select=c::emit_grouped_selection(entry, {124, 228}, regs.selection, app::k0_grouped_labels);
    const auto packed=c::emit_grouped_arguments(select, app::k0_packed_record, regs.packed);
    const auto external=c::emit_external_arguments(select, select.table_base, app::k0_external_record,
        app::k0_external_registers(regs.packed.fields));
    for (const auto* route:{&packed, &external}) {
        const bool ext=route->form==c::argument_form::external;
        const unsigned prefix=ext ? 0 : 8, stride=ext ? 228 : 124, a_offset=ext ? 32 : 16;
        instruction_machine memory;
        memory.memory.resize((prefix+2*stride)/4);
        for (unsigned i=0;i<2;++i) {
            const auto index=(prefix+i*stride)/4;
            memory.memory[index]=i==0 ? 33 : 65;
            memory.memory[index+1]=32;
            memory.memory[index+2]=1;
            memory.memory[index+a_offset/4]=0x810000+i*0x1000;
            memory.memory[index+a_offset/4+1]=0x2;
        }
        memory.write(entry.argument_base.range, memory.base);
        memory.write(entry.gemm_count, 2);
        memory.write(entry.arg_type.range, ext ? 0xbf02 : 0xbf01);
        memory.write(entry.gsu.range, 1);
        memory.write(entry.workgroups.range.part(0), 2);
        REQUIRE(memory.execute(select.instructions)==(ext ? "label_LoadExternalStruct" : ""));
        REQUIRE((memory.read(select.problem_index)==1 && memory.read(select.local_workgroup)==0));
        (void)memory.execute(route->instructions);
        memory.wait();
        REQUIRE((route->grouped && !route->pointer_array_offsets && route->grouped->record_stride==stride));
        REQUIRE(memory.read(route->grouped->record_base.range)==memory.base+prefix+stride);
        REQUIRE(memory.read(route->fields.a)==0x200811000ULL);
        REQUIRE((route->fields.a.first==28 && memory.read(route->fields.m)==65));
        const auto a_load=std::pair{ext ? 260u : 148u, ext ? 8u : 64u};
        REQUIRE(std::find(memory.loads.begin(), memory.loads.end(), a_load)!=memory.loads.end());
    }
}

} // namespace

TEST_CASE("Ordinary argument routes retain inline fields and pointer array offsets", "[integration]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    ordinary(entry.bindings);
}

TEST_CASE("Grouped argument routes select the correct packed or external record", "[integration]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    grouped(entry.bindings);
}
