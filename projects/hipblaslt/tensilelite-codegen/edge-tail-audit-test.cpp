// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-output.hpp"
#include "app/k0-reduction.hpp"
#include "output-test-lane.hpp"

#include <iostream>

namespace {
namespace cg = tensilelite::codegen;
namespace ot = cg::output_test;
constexpr cg::Reg reached = cg::s(96);
constexpr cg::BatchReadScratch scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};

struct ReductionAudit {
    cg::k0::SplitPartition partition;
    cg::k0::ReductionPrograms reduction;
    cg::Reg packed_gsu;
};

ReductionAudit make_reduction() {
    const auto entry = cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    const auto routed = cg::k0::emit_grouped_route(entry);
    auto ordinary = routed.packed_arguments;
    ordinary.route = cg::ArgumentRoute::Ordinary;
    const auto grid = cg::k0::emit_launch_grid(entry,routed.selected,ordinary.fields);
    auto partition = cg::k0::emit_split_partition(grid.ordinary,entry,ordinary.fields,scratch);
    auto bases = cg::k0::emit_batch_addresses(ordinary,entry,scratch);
    auto reduction = cg::k0::emit_reduction(ordinary,routed.packed_arguments,entry,bases,
                                             partition.traversal,{0,4});
    return {std::move(partition),std::move(reduction),entry.split_config};
}

cg::ReferenceProgram compose_output(const ot::Bindings& bindings) {
    auto output = cg::k0::emit_output(bindings.setup,bindings.tile,bindings.fields);
    auto program = std::move(output.beta_zero);
    program.instructions.append(output.beta_active.instructions);
    program.formats.insert(program.formats.end(),output.beta_active.formats.begin(),output.beta_active.formats.end());
    return program;
}

Machine count_steps(const ReductionAudit& audit,unsigned k,unsigned full,unsigned tail) {
    Machine machine;
    machine.regs[audit.packed_gsu.first] = 1;
    machine.regs[audit.partition.coordinates.split_index.first] = 0;
    machine.regs[audit.partition.traversal.summation_size.reg.first] = k;
    machine.run(audit.partition.counts.full_count);
    assert(machine.regs[audit.partition.traversal.full_steps.reg.first] == full);
    machine.run(audit.partition.counts.tail_count);
    assert(machine.regs[audit.partition.traversal.tail_steps.reg.first] == tail);
    return machine;
}

void check_tail_branch(const ReductionAudit& audit,unsigned k,unsigned full,unsigned tail) {
    auto machine = count_steps(audit,k,full,tail);
    auto guard = audit.reduction.tail.guard.instructions;
    guard.emit("s_mov_b32",{reached,std::int64_t(1)});
    guard.label(cg::k0::reduction_tail_names().skip_loop);
    machine.run(guard);
    assert(machine.regs[reached.first] == unsigned(tail != 0));
    assert(machine.regs[audit.partition.traversal.consumed_tail_steps.reg.first] == 0);
}

void check_single_tail_element() {
    const auto registers = cg::k0::reduction_tail_registers({0,4});
    const auto names = cg::k0::reduction_tail_names();
    cg::ReferenceProgram masks;
    cg::emit_tail_masks(masks,registers,names);
    for(unsigned lane : {0u,16u}) {
        Machine machine;
        machine.vector_regs[registers.serial.first] = lane;
        machine.regs[registers.loop_count.first] = 1;
        machine.regs[registers.summation_size.first] = 33;
        machine.pair(registers.a.values,0x4444333322221111);
        machine.pair(registers.b.values,0x8888777766665555);
        for(const auto& node : masks.instructions.nodes()) {
            const auto* op = std::get_if<cg::Instruction>(&node);
            if(!op) continue;
            const auto& a = op->operands;
            if(op->opcode == "v_cmp_ge_i32" || op->opcode == "v_cmp_lt_i32") {
                const auto lhs = std::bit_cast<std::int32_t>(machine.read(a[1]));
                const auto rhs = std::bit_cast<std::int32_t>(machine.read(a[2]));
                machine.pair(std::get<cg::Reg>(a[0]),op->opcode == "v_cmp_ge_i32" ? lhs >= rhs : lhs < rhs);
            } else if(op->opcode == "v_lshlrev_b64") {
                const auto pair = machine.pair(std::get<cg::Reg>(a[2]));
                machine.pair(std::get<cg::Reg>(a[0]),pair << (machine.read(a[1]) & 63));
            } else if(op->opcode == "s_cbranch_scc1") {
                assert(std::get<std::string>(a[0]) == names.mask_done);
                if(machine.carry) break;
            } else {
                cg::Sequence instruction;
                if(a.size() == 4) instruction.emit(op->opcode,{a[0],a[1],a[2],a[3]});
                else if(a.size() == 3) instruction.emit(op->opcode,{a[0],a[1],a[2]});
                else {
                    assert(a.size() == 2);
                    instruction.emit(op->opcode,{a[0],a[1]});
                }
                machine.run(instruction);
            }
        }
        assert(machine.pair(registers.a.values) == (lane == 0 ? 0x1111000000000000 : 0));
        assert(machine.pair(registers.b.values) == (lane == 0 ? 0x5555000000000000 : 0));
    }
}

void check_output_edge(const ot::Bindings& bindings,const cg::ReferenceProgram& output) {
    constexpr std::array expected{-1.25f,-0.25f,0.75f,1.75f};
    for(const ot::Lane lane : {ot::Lane{33,32,32,0},ot::Lane{33,32,33,0}}) {
        auto machine = ot::make_lane(bindings,lane,0,0);
        machine.run(output);
        ot::expect_stores(machine,lane,lane.x == 32 ? std::span<const float>(expected) : std::span<const float>{});
    }
}

void check_grouped_stop() {
    const auto entry = cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    auto guard = entry.grouped_early_stop.instructions;
    guard.emit("s_mov_b32",{reached,std::int64_t(1)});
    for(unsigned n : {0u,32u}) {
        Machine machine;
        machine.regs[cg::k0::entry_registers.size_n.first] = n;
        machine.run(guard);
        assert(machine.regs[reached.first] == unsigned(n == 32));
        assert(machine.loads == 0 && machine.stores.empty());
    }
}

void check_zero_k(const ReductionAudit& audit,const ot::Bindings& bindings,const cg::ReferenceProgram& output) {
    auto reduction = count_steps(audit,0,0,0);
    auto prefetch = audit.reduction.first_prefetch.instructions;
    prefetch.emit("s_endpgm");
    prefetch.label("label_ShadowInitStart");
    prefetch.emit("s_mov_b32",{reached,std::int64_t(1)});
    reduction.run(prefetch);
    assert(reduction.regs[reached.first] == 1 && reduction.buffer_reads.empty());

    constexpr ot::Lane lane{32,32,0,0};
    constexpr std::array expected{1.0f,2.0f,3.0f,4.0f};
    auto machine = ot::make_lane(bindings,lane,0,0x3f800000,1.0f);
    machine.lds[0] = 0;
    machine.accumulator_regs.fill(0);
    machine.verify_buffer_waits = true;
    for(unsigned row=0;row<expected.size();++row)
        machine.memory.emplace(ot::c_base + 4 * row * ot::stride_c,std::bit_cast<std::uint32_t>(expected[row]));
    machine.run(output);
    assert(machine.buffer_reads.size() == 4);
    ot::expect_stores(machine,lane,expected);
}
}

int main() {
    const auto audit = make_reduction();
    const auto bindings = ot::make_bindings();
    const auto output = compose_output(bindings);
    check_tail_branch(audit,31,0,31);
    check_tail_branch(audit,32,1,0);
    check_tail_branch(audit,33,1,1);
    check_single_tail_element();
    check_output_edge(bindings,output);
    std::cout << "edge-tail\n";
    check_grouped_stop();
    std::cout << "grouped-zero-n-stop\n";
    check_zero_k(audit,bindings,output);
    std::cout << "zero-k-output\n";
}
