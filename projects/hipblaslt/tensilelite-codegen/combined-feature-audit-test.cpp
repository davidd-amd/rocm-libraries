// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-workspace.hpp"
#include "batch-test-machine.hpp"

#include <iostream>

namespace {
namespace cg = tensilelite::codegen;
constexpr cg::BatchReadScratch scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};

struct Route {
    cg::KernelEntryBindings entry;
    cg::RoutedArguments arguments;
    cg::RawGrid raw;
};

Route ordinary_route() {
    const auto entry = cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    const auto grouped = cg::k0::emit_grouped_route(entry);
    auto arguments = grouped.packed_arguments;
    arguments.route = cg::ArgumentRoute::Ordinary;
    auto raw = cg::k0::emit_launch_grid(entry,grouped.selected,arguments.fields).ordinary;
    raw.instructions.label(cg::k0::grouped_names().route_join);
    return {entry,std::move(arguments),std::move(raw)};
}

Machine pointer_launch(const Route& route,unsigned k,std::uint32_t alpha) {
    Machine machine;
    machine.regs[route.entry.argument_type.first] = 3;
    machine.regs[route.entry.split_config.first] = 1;
    machine.regs[route.entry.workgroups.part(2).first] = 3;
    machine.regs[route.arguments.fields.m.first] = 32;
    machine.regs[route.arguments.fields.n.first] = 32;
    machine.regs[route.arguments.fields.k.first] = k;
    machine.regs[route.arguments.fields.alpha.first] = alpha;
    machine.regs[8] = machine.regs[9] = 2;
    machine.pair(route.entry.kernarg,0x3010);
    return machine;
}

std::string_view first_vector_opcode(const cg::Sequence& program) {
    for(const auto& node : program.nodes()) {
        const auto* operation = std::get_if<cg::Instruction>(&node);
        if(operation && operation->opcode.starts_with("v_")) return operation->opcode;
    }
    return {};
}

void check_pointer_case(const Route& route,unsigned packed_k,std::uint32_t alpha,bool read_inputs) {
    const auto& fields = route.arguments.fields;
    const auto batches = cg::k0::emit_batch_addresses(route.arguments,route.entry,scratch);
    const auto guard = cg::emit_alpha_zero_guard(fields.alpha,fields.k,"label_AlphaNonZero",cg::WavefrontSize::wave64);
    constexpr std::array array_base{0x1000u,0x4000u}, offsets{0x309cu,0x30a4u};
    const std::array inputs{fields.a,fields.b};
    for(unsigned index=0;index<inputs.size();++index) {
        const auto& addresses = batches.programs[index+2].instructions;
        auto sequence = guard;
        sequence.append(addresses);
        auto machine = pointer_launch(route,packed_k,alpha);
        machine.pair(inputs[index],array_base[index]);
        if(read_inputs)
            machine.memory = {{array_base[index]+24,0x2000},{offsets[index],16}};
        machine.run(sequence,false,first_vector_opcode(addresses));
        assert(machine.regs[fields.k.first] == (read_inputs ? 32u : 0u));
        assert(machine.loads == (read_inputs ? 2u : 0u));
        if(read_inputs) assert(machine.pair(batches.descriptors[index]) == 0x200e);
    }

    auto output = pointer_launch(route,packed_k,alpha);
    output.pair(fields.c,0x7000);
    output.pair(fields.d,0x8000);
    output.memory = {{0x7018,0x9000},{0x8018,0xa000},{0x3094,16},{0x308c,20}};
    output.run(batches.programs[4]);
    assert(output.loads == 4);
    assert(output.pair(batches.descriptors[2]) == 0x9010);
    assert(output.pair(batches.descriptors[3]) == 0xa014);
}

void check_hoisted_load_rejected(const Route& route) {
    const auto& fields = route.arguments.fields;
    const auto batches = cg::k0::emit_batch_addresses(route.arguments,route.entry,scratch);
    const auto guard = cg::emit_alpha_zero_guard(fields.alpha,fields.k,"label_AlphaNonZero",cg::WavefrontSize::wave64);
    for(unsigned index : {2u,3u}) {
        const auto& addresses = batches.programs[index].instructions;
        const auto load = std::ranges::find_if(addresses.nodes(),[](const auto& node) {
            const auto* instruction = std::get_if<cg::Instruction>(&node);
            return instruction && instruction->opcode == "s_load_dwordx2";
        });
        assert(load != addresses.nodes().end());
        const auto& instruction = std::get<cg::Instruction>(*load);
        const auto& operands = instruction.operands;
        auto machine = pointer_launch(route,32,0);
        machine.pair(std::get<cg::Reg>(operands[1]),0x1018);
        machine.memory = {{0x1018,0x2000}};
        cg::Sequence hoisted;
        hoisted.emit(instruction.opcode,{operands[0],operands[1],operands[2]});
        hoisted.append(guard);
        hoisted.append(addresses);
        machine.run(hoisted,false,first_vector_opcode(addresses));
        assert(machine.regs[fields.k.first] == 0 && machine.loads == 1);
    }
}

void check_split_edge(const Route& route) {
    constexpr unsigned m=33,n=32,k=160;
    constexpr std::uint64_t workspace_base=0x10000;
    constexpr std::array<std::array<std::uint64_t,4>,2> writes{{
        {0x10080,0x10104,0x10188,0x1020c},
        {0x11100,0x11184,0x11208,0x1128c},
    }};
    const auto& fields = route.arguments.fields;
    const auto part = cg::k0::emit_split_partition(route.raw,route.entry,fields,scratch);
    const auto bases = cg::k0::emit_k0_output_batch(route.arguments,route.entry,{part.tile.y,part.tile.batch});
    const auto address = cg::k0::emit_workspace_address(part,fields,bases);
    constexpr cg::AccumulatorRange accumulators{0,4};
    const auto output = cg::k0::emit_workspace_output(part,fields,address,accumulators);
    constexpr std::array expected_step_count{3u,2u};
    constexpr std::array expected_first_step{0u,1u};
    constexpr std::array expected_later_steps{4u,3u};
    for(unsigned split=0;split<2;++split) {
        Machine tile;
        tile.regs[route.entry.workgroups.part(0).first] = 2*split+1;
        tile.regs[route.entry.split_config.first] = 2;
        tile.regs[route.entry.wgm.first] = 1;
        tile.regs[cg::k0::tile_counts[0].first] = 2;
        tile.regs[cg::k0::tile_counts[1].first] = 1;
        tile.run(route.raw.instructions);
        tile.run(part.coordinates.instructions);
        tile.run(part.tile.instructions);
        assert(tile.regs[part.coordinates.split_index.first] == split);
        assert(tile.regs[part.tile.x.first] == 1 && tile.regs[part.tile.y.first] == 0);
        tile.regs[fields.k.first] = k;
        tile.run(part.read_offsets[0]);
        const auto first = tile.pair(scratch.split_and_address) / 32;
        tile.run(part.increments.instructions);
        const auto step = tile.regs[64] / 64;
        tile.run(part.counts.full_count);
        const auto steps = tile.regs[part.counts.loop_count.first];
        assert(first == expected_first_step[split] && step == 2 && steps == expected_step_count[split]);
        assert(first + (steps-1)*step == expected_later_steps[split]);
        tile.run(part.counts.tail_count);
        assert(tile.regs[part.traversal.tail_steps.reg.first] == 0);

        tile.pair(fields.c,workspace_base);
        tile.pair(fields.d,workspace_base);
        tile.regs[fields.m.first] = m;
        tile.regs[fields.n.first] = n;
        tile.regs[fields.batch_count.first] = 1;
        tile.regs[fields.stride_c0.first] = tile.regs[fields.stride_d0.first] = m;
        tile.regs[fields.stride_c1.first] = tile.regs[fields.stride_d1.first] = m*n;
        tile.run(bases.instructions.instructions);
        tile.run(address.instructions.instructions);
        assert(tile.pair(address.descriptor_d) == (split == 0 ? 0x10000 : 0x11080));
        for(unsigned serial : {0u,1u}) {
            auto lane = tile;
            lane.vector_regs[cg::k0::entry_registers.serial.first] = serial;
            lane.run(output.coordinates.instructions.instructions);
            assert(lane.vector_regs[output.coordinates.coordinates[0].first] == (serial == 0 ? 32u : 33u));
            lane.run(output.stores.instructions,false,"s_getpc_b64");
            assert(lane.stores.size() == (serial == 0 ? 4u : 0u));
            for(unsigned i=0;i<lane.stores.size();++i)
                assert(lane.stores[i].first == writes[split][i]);
        }
    }
}
}

int main() {
    const auto route = ordinary_route();
    check_pointer_case(route,0,0x3f800000,false);
    check_pointer_case(route,0,0,false);
    check_pointer_case(route,32,0x3f800000,true);
    std::cout << "pointer-array-zero-effective-k\n";
    check_pointer_case(route,32,0,false);
    check_pointer_case(route,32,0x80000000,false);
    check_hoisted_load_rejected(route);
    std::cout << "pointer-array-alpha-zero-in-kernel\n";
    check_split_edge(route);
    std::cout << "split-edge-interaction\n";
}
