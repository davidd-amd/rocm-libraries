// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch-test-machine.hpp"
#include "stagger-tail.hpp"

#include <array>
#include <cassert>
#include <cstdint>

namespace codegen=tensilelite::codegen;

namespace {
struct TensorState {
    std::uint64_t base, shadow;
    std::uint32_t limit;
    bool operator==(const TensorState&) const=default;
};

struct RepairCase {
    unsigned iteration;
    std::array<unsigned,2> increments;
    std::array<std::int64_t,2> wraps;
    std::array<TensorState,2> input,expected;
};

std::array<TensorState,2> repair_on_cpu(const codegen::ReferenceProgram& program,
    const std::array<codegen::StaggerTailTensor,2>& tensors,const codegen::StaggerTailInputs& in,
    const RepairCase& test) {
    Machine machine;
    const auto reg=[&](codegen::Reg role)->std::uint32_t& {
        assert(role.bank==codegen::Bank::Scalar && role.width==1);
        return machine.regs.at(role.first);
    };
    reg(in.stagger_iteration.reg)=test.iteration;
    for(std::size_t i=0;i<tensors.size();++i) {
        const auto& tensor=tensors[i].address;
        machine.pair(tensor.descriptor.reg,test.input[i].base);
        machine.pair(tensor.shadow_limit.reg,test.input[i].shadow);
        machine.pair(tensor.wrap.reg,std::uint64_t(test.wraps[i]));
        reg(tensor.increment.reg)=test.increments[i];
        reg(tensor.descriptor.reg.part(2))=test.input[i].limit;
        reg(tensor.descriptor.reg.part(3))=0x20000;
    }
    machine.run(program.instructions);
    assert(machine.loads==0);

    std::array<TensorState,2> result{};
    for(std::size_t i=0;i<tensors.size();++i) {
        const auto& tensor=tensors[i].address;
        result[i]={machine.pair(tensor.descriptor.reg),machine.pair(tensor.shadow_limit.reg),
                   reg(tensor.descriptor.reg.part(2))};
        assert(machine.pair(tensor.wrap.reg)==std::uint64_t(test.wraps[i]));
        assert(reg(tensor.increment.reg)==test.increments[i]);
        assert(reg(tensor.descriptor.reg.part(3))==0x20000);
    }
    assert(reg(in.stagger_iteration.reg)==test.iteration);
    return result;
}

void check_tail_repair() {
    using codegen::s;
    const std::array tensors{
        codegen::StaggerTailTensor{'A',{{s(12,4),"srd_a"},{s(24,2),"limit_a"},{s(28,2),"wrap_a"},{s(40),"inc_a"}},
                                  "negative_a","done_a"},
        codegen::StaggerTailTensor{'B',{{s(16,4),"srd_b"},{s(26,2),"limit_b"},{s(30,2),"wrap_b"},{s(41),"inc_b"}},
                                  "negative_b","done_b"}};
    const codegen::StaggerTailInputs in{{s(44),"iter"},s(48,2),3};
    const auto program=codegen::emit_stagger_tail_removal(tensors,in);
    for(const auto& node:program.instructions.nodes()) {
        if(const auto* inst=std::get_if<codegen::Instruction>(&node))
            for(const auto& operand:inst->operands)
                if(const auto* binding=std::get_if<codegen::Reg>(&operand))
                    assert(binding->bank==codegen::Bank::Scalar && binding->width==1);
    }
    constexpr std::array cases{
        RepairCase{1,{64,96},{256,-64},
            {{{0x100000008,0x1000000ff,0},{0x200000008,0x200,0}}},
            {{{0xffffff88,0x10000017f,0xffffffff},{0x200000108,0x100,0x100}}}},
        RepairCase{8,{64,96},{256,-64},
            {{{0x100000008,0x1000000ff,0},{0x200000008,0x200,0}}},
            {{{0xfffffdc8,0x10000033f,0xffffffff},{0x1fffffe68,0x3a0,0x3a0}}}},
        RepairCase{1,{0x80000010,32},{0,0},
            {{{0xfffffff8,0x100000040,0},{0x1fffffff0,0x100,0}}},
            {{{0x200000018,0x20,0x20},{0x200000030,0xc0,0xc0}}}},
        RepairCase{5,{0x80000010,32},{0,0},
            {{{0x300000030,0xff,0},{0x100000010,0x100,0}}},
            {{{0x200000010,0x10000011f,0xffffffff},{0xffffffd0,0x140,0x140}}}},
    };
    for(const auto& test:cases)
        assert(repair_on_cpu(program,tensors,in,test)==test.expected);

    auto invalid=in;
    invalid.scratch=tensors[0].address.shadow_limit.reg;
    try {
        (void)codegen::emit_stagger_tail_removal(tensors,invalid);
        assert(false && "scratch clobbers one of the descriptor bindings");
    } catch(const std::invalid_argument&) {
    }
}
}

int main() {
    check_tail_repair();
}
