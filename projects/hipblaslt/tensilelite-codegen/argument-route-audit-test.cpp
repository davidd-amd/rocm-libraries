// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "batch-test-machine.hpp"
#include "host-argument-policy.hpp"
#include "pinned-host-record.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace cg = tensilelite::codegen;
namespace {
constexpr auto& launch_layout = tensilelite::app::k0_launch_argument_layout;
constexpr auto matrix_a = launch_layout.find("A");
constexpr auto batch_c = launch_layout.find("batchOffsetC");
static_assert(launch_layout.payload_bytes == 172 && launch_layout.segment_bytes == 176);
static_assert(matrix_a.offset == 32 && cg::bytes(matrix_a.argument.type) == 8);
static_assert(batch_c.offset == 148 && cg::bytes(batch_c.argument.type) == 8);
static_assert(launch_layout.find("batchOffsetD").offset == 140);
static_assert(launch_layout.find("batchOffsetA").offset == 156);
static_assert(launch_layout.find("batchOffsetB").offset == 164);
static_assert(cg::k0::grouped_layout.size == 124 && cg::k0::external_layout.stride == 228);
static_assert(sizeof(pinned_host::DeviceUserArguments<float>) == 196);
static_assert(cg::k0::external_layout.field_address(1, cg::ExternalField::a) == 260);

constexpr cg::HostArgumentPolicy k0_host{{false, true}, true, true, true, cg::SplitEncoding::Version3};
constexpr cg::ArgumentBatching strided{{false, true}, cg::BatchStorage::Strided};
constexpr cg::ArgumentBatching pointer_array{{false, true}, cg::BatchStorage::PointerArray};
constexpr cg::ArgumentBatching grouped{{true, true}, cg::BatchStorage::Strided};
static_assert(cg::validate_argument_form(cg::ArgumentForm::Inline, strided, 1, k0_host)
              == cg::ArgumentFormDecision::Permitted);
static_assert(cg::validate_argument_form(cg::ArgumentForm::PointerArray, pointer_array, 1, k0_host)
              == cg::ArgumentFormDecision::Permitted);
static_assert(cg::validate_argument_form(cg::ArgumentForm::GroupedPacked, grouped, 1, k0_host)
              == cg::ArgumentFormDecision::GroupedModeMismatch);
static_assert(cg::validate_argument_form(cg::ArgumentForm::External, grouped, 1, k0_host)
              == cg::ArgumentFormDecision::GroupedModeMismatch);

std::string instruction_text(const cg::Sequence& instructions) {
    std::ostringstream text;
    text << instructions;
    return text.str();
}

bool dispatches_to_grouped(const cg::KernelEntry& entry, unsigned argument_type) {
    auto dispatch = entry.ordinary_dispatch.instructions;
    dispatch.emit("s_endpgm");
    dispatch.label(entry.routes.grouped);
    dispatch.emit("s_mov_b32", {cg::s(63), std::int64_t(1)});
    Machine state;
    state.regs[entry.bindings.decoded_type.first] = argument_type;
    state.run(dispatch);
    return state.regs[63] == 1;
}

void check_ordinary(const cg::KernelEntry& entry) {
    assert(!dispatches_to_grouped(entry, 0));
    assert(instruction_text(entry.ordinary.instructions).find(
               "  s_add_u32 s0, s0, 16\n  s_addc_u32 s1, s1, 0\n") != std::string::npos);
    const std::array loads{cg::ArgumentLoad{matrix_a, cg::s(28, 2)}};
    const auto program = cg::inline_arguments(loads, entry.bindings.kernarg, cg::s(62));
    assert(instruction_text(program) ==
           "  s_load_dwordx2 s[28:29], s[0:1], 32\n"
           "  s_waitcnt lgkmcnt(0)\n"
           "  s_mov_b32 s62, 1\n");
    Machine state;
    state.pair(entry.bindings.kernarg, 0x3000);
    state.memory = {{0x3020, 0x123456789abcdef0}};
    state.run(program);
    assert(state.pair(cg::s(28, 2)) == 0x123456789abcdef0);
    assert(state.loads == 1 && state.regs[62] == 1);
}

cg::GroupedSelection select_grouped(const cg::KernelEntryBindings& entry) {
    return cg::emit_grouped_selection(
        {entry.gemm_count, entry.argument_type, entry.split_config},
        entry.workgroups.part(0), entry.kernarg,
        {cg::s(16), cg::s(14), cg::s(15), cg::s(24, 4), cg::s(48, 2),
         cg::s(54), cg::s(55), cg::s(52), cg::s(53), cg::s(50)},
        cg::k0::grouped_layout, cg::k0::external_layout.stride, cg::k0::grouped_names());
}

void check_grouped(const cg::KernelEntry& entry, const cg::GroupedSelection& selection,
                   const cg::RoutedArguments& packed) {
    assert(dispatches_to_grouped(entry, 1));
    const std::array workgroups{2u, 3u};
    const auto first = cg::select_grouped_record(workgroups, 1, cg::k0::grouped_layout).value();
    const auto boundary = cg::select_grouped_record(workgroups, 2, cg::k0::grouped_layout).value();
    const auto second = cg::select_grouped_record(workgroups, 3, cg::k0::grouped_layout).value();
    assert(first.index == 0 && first.local_workgroup == 1 && first.byte_offset == 8);
    assert(boundary.index == 1 && boundary.local_workgroup == 0 && boundary.byte_offset == 132);
    assert(second.index == 1 && second.local_workgroup == 1 && second.byte_offset == 132);
    assert(!cg::select_grouped_record(workgroups, 5, cg::k0::grouped_layout));
    assert(selection.problem_index.first == 49 && selection.local_workgroup.first == 2);
    assert(packed.route == cg::ArgumentRoute::GroupedPacked && packed.local_workgroup.first == 2);
    assert(packed.record_base.first == 0 && !packed.live_problem_index && !packed.batch_byte_offsets);
    assert(packed.fields.a.first == 28 && packed.fields.a.width == 2);
    assert(packed.fields.b.first == 30 && packed.fields.c.first == 40 && packed.fields.d.first == 38);
    assert(packed.fields.alpha.first == 36 && packed.fields.beta.first == 37);
    assert(instruction_text(packed.instructions.instructions) ==
           "  s_lshl2_add_u32 s0, s20, s0\n"
           "  s_addc_u32 s1, s1, 0\n"
           "  s_mul_i32 s49, s49, 124\n"
           "  s_add_u32 s0, s0, s49\n"
           "  s_addc_u32 s1, s1, 0\n"
           "  s_load_dwordx16 s[28:43], s[0:1], 16\n"
           "  s_load_dwordx2 s[44:45], s[0:1], 80\n"
           "  s_branch label_LoadExternalStructEnd\n");
}

void check_external(const cg::KernelEntry& entry, const cg::GroupedSelection& selection) {
    assert(dispatches_to_grouped(entry, 2));
    const auto external = cg::emit_external_arguments(selection, selection.table_base, cg::k0::external_layout,
        {selection.table_base, selection.problem_index, {cg::s(38, 2)}, {cg::s(40, 2)},
         {cg::s(28, 2)}, {cg::s(30, 2)}, {cg::s(42, 2)}, {cg::s(44, 2)},
         {cg::s(32, 2)}, {cg::s(34, 2)}, {cg::s(36)}, cg::s(37)}, cg::k0::grouped_names());
    assert(external.route == cg::ArgumentRoute::GroupedExternal && external.local_workgroup.first == 2);
    assert(external.record_base.first == 0 && !external.live_problem_index && !external.batch_byte_offsets);
    assert(external.fields.a.first == 28 && external.fields.a.width == 2);
    assert(external.fields.c.first == 40 && external.fields.alpha.first == 36 && external.fields.beta.first == 37);
    Machine state;
    state.pair(selection.table_base, 0x1000);
    state.regs[selection.problem_index.first] = 1;
    state.memory = {
        {0x1020, 0x1111222233334444}, {0x10f4, 0x1111222233334444},
        {0x10fc, 0x4f00}, {0x1104, 0x88889999aaaabbbb}, {0x110c, 0x3000},
        {0x1114, 0x40}, {0x111c, 0x41}, {0x1124, 0x42}, {0x112c, 0x43},
    };
    assert(instruction_text(external.instructions.instructions).find(
               "  s_load_dwordx2 s[28:29], s[0:1], 32\n") != std::string::npos);
    state.run(external.instructions.instructions, false, "s_load_dword");
    assert(state.pair(external.record_base) == 0x10e4 && state.loads == 8);
    assert(state.pair(external.fields.a) == 0x88889999aaaabbbb);
}

void check_pointer_array(const cg::KernelEntry& entry, cg::RoutedArguments arguments) {
    assert(!dispatches_to_grouped(entry, 3));
    arguments.route = cg::ArgumentRoute::Ordinary;
    constexpr auto offsets = cg::k0::output_batch_pointer_offsets(cg::s(0, 2));
    static_assert(offsets.c.argument.name == "batchOffsetC" && offsets.c.offset == 132);
    static_assert(offsets.d.argument.name == "batchOffsetD" && offsets.d.offset == 124);
    static_assert(16 + offsets.c.offset == batch_c.offset);
    const cg::BatchReadScratch scratch{cg::s(16, 2), cg::s(18, 2), cg::s(20), cg::v(12)};
    const auto batch = cg::k0::emit_batch_addresses(arguments, entry.bindings, scratch);
    assert(instruction_text(batch.programs[2].instructions).find(
               "  s_load_dwordx2 s[16:17], s[0:1], 140\n") != std::string::npos);
    assert(instruction_text(batch.programs[3].instructions).find(
               "  s_load_dwordx2 s[16:17], s[0:1], 148\n") != std::string::npos);
    assert(instruction_text(batch.programs[4].instructions).find(
               "  s_load_dwordx2 s[72:73], s[0:1], 132\n") != std::string::npos);
    Machine state;
    state.pair(entry.bindings.kernarg, 0x3010);
    state.pair(arguments.fields.c, 0x1000);
    state.pair(arguments.fields.d, 0x4000);
    state.regs[entry.bindings.argument_type.first] = 3;
    state.regs[entry.bindings.split_config.first] = 1;
    state.regs[batch.batch_index.first] = 3;
    state.regs[8] = state.regs[9] = 2;
    auto strided = state;
    strided.regs[entry.bindings.argument_type.first] = 0;
    strided.regs[arguments.fields.stride_c1.first] = 6;
    strided.regs[arguments.fields.stride_d1.first] = 5;
    strided.run(batch.programs[4]);
    assert(strided.pair(batch.descriptors[2]) == 0x1048 && strided.pair(batch.descriptors[3]) == 0x403c);
    assert(strided.loads == 0);

    state.memory = {{0x1018, 0x2000}, {0x4018, 0x5000}, {0x3094, 16}, {0x308c, 20}};
    state.run(batch.programs[4]);
    assert(state.pair(batch.descriptors[2]) == 0x2010 && state.pair(batch.descriptors[3]) == 0x5014);
    assert(state.loads == 4);
}
}

int main() {
    const auto entry = cg::emit_kernel_entry(cg::k0::entry_inputs(), cg::k0::entry_registers);
    const auto selection = select_grouped(entry.bindings);
    const auto packed = cg::emit_grouped_arguments(selection, cg::k0::grouped_layout,
        {cg::s(24, 4), cg::s(28, 16), cg::s(44, 2)}, cg::k0::grouped_names());
    check_ordinary(entry);
    std::cout << "ordinary-inline\n";
    check_grouped(entry, selection, packed);
    std::cout << "grouped-packed\n";
    check_external(entry, selection);
    std::cout << "external-record\n";
    check_pointer_array(entry, packed);
    std::cout << "pointer-array\n";
}
