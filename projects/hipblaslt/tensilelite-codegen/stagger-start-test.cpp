// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch-test-machine.hpp"
#include "stagger-start.hpp"

namespace cg=tensilelite::codegen;

int main() {
    const cg::MappedTile tile{{},cg::s(2),cg::s(3),cg::s(4)};
    const cg::StaggerStartInputs input{
        {cg::s(5),"settings"},{cg::s(6),"original_count"},{cg::s(7),"full_steps"},{cg::s(8),"grid_x"},
        {{{{cg::s(32,4),"descriptorA"},{cg::s(36,2),"shadowA"},{cg::s(38,2),"wrapA"},{cg::s(40),"incA"}},
          {{cg::s(44,4),"descriptorB"},{cg::s(48,2),"shadowB"},{cg::s(50,2),"wrapB"},{cg::s(52),"incB"}}}},2};
    const cg::StaggerStartRegisters scratch{cg::s(10,2),cg::s(12),cg::s(13),{cg::s(14),"wrap_iter"}};
    const auto emitted=cg::emit_stagger_initialization(tile,input,scratch);
    const auto setup=[&](unsigned selector,unsigned full_steps,unsigned original_count) {
        Machine machine;
        machine.regs[tile.x.first]=6;
        machine.regs[tile.y.first]=1;
        machine.regs[input.packed.reg.first]=(selector<<13)|(1u<<8)|8;
        machine.regs[input.original_count.reg.first]=original_count;
        machine.regs[input.full_count.reg.first]=full_steps;
        machine.regs[input.groups_x.reg.first]=8;
        machine.regs[input.tensors[0].increment.reg.first]=64;
        machine.regs[input.tensors[1].increment.reg.first]=128;
        machine.pair(input.tensors[0].descriptor.reg,0xfffffff0ULL);
        machine.pair(input.tensors[1].descriptor.reg,0x8000ULL);
        machine.pair(input.tensors[0].shadow_limit.reg,0x100000008ULL);
        machine.pair(input.tensors[1].shadow_limit.reg,0x200000010ULL);
        machine.run(emitted.instructions.instructions);
        return machine;
    };
    auto rotated=setup(1,8,8);
    assert(rotated.regs[emitted.wrap_iteration.first]==4);
    assert(rotated.pair(input.tensors[0].descriptor.reg)==0x100000070ULL);
    assert(rotated.pair(input.tensors[1].descriptor.reg)==0x8100ULL);
    assert(rotated.pair(input.tensors[0].shadow_limit.reg)==0xffffff88ULL);
    assert(rotated.pair(input.tensors[1].shadow_limit.reg)==0x1ffffff10ULL);
    assert(rotated.regs[input.tensors[0].descriptor.reg.first+2]==0xffffff88u);
    assert(rotated.regs[input.tensors[1].descriptor.reg.first+2]==0xffffffffu);
    assert(rotated.pair(input.tensors[0].wrap.reg)==static_cast<std::uint64_t>(-448));
    assert(rotated.pair(input.tensors[1].wrap.reg)==static_cast<std::uint64_t>(-896));

    for(unsigned selector:{0u,2u,3u,4u}) {
        const auto other=setup(selector,8,8);
        const auto expected=selector==0 || selector==3 ? 6u:8u;
        assert(other.regs[emitted.wrap_iteration.first]==expected);
    }
    const auto empty=setup(1,0,0);
    assert(empty.regs[emitted.wrap_iteration.first]==2);
    assert(empty.pair(input.tensors[0].descriptor.reg)==0xfffffff0ULL);
    assert(empty.pair(input.tensors[0].wrap.reg)==64);
    assert(empty.pair(input.tensors[1].wrap.reg)==128);
    const auto different_counters=setup(1,7,8);
    assert(different_counters.pair(input.tensors[0].wrap.reg)==static_cast<std::uint64_t>(-384));

    auto incompatible=scratch;
    incompatible.product=cg::s(32,2);
    try {
        (void)cg::emit_stagger_initialization(tile,input,incompatible);
        assert(false && "stagger scratch overlaps a tensor descriptor");
    } catch(const std::invalid_argument&) {
    }
}
