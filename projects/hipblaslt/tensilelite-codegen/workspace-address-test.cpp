// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch-test-machine.hpp"
#include "workspace-address.hpp"

namespace cg=tensilelite::codegen;
namespace {
const cg::OutputBatchAddresses output{{},cg::s(52,4),cg::s(56,4)};
constexpr cg::WorkspaceAddressRegisters scratch{cg::s(60,2),cg::s(62,2)};
const cg::WorkspaceAddressInputs layout{{cg::s(64),"packed"},{cg::s(65),"split"},
    {cg::s(66),cg::s(67),cg::s(68)},{{{cg::s(69),"leading"},{cg::s(70),"batch_stride"}}},
    2,cg::gsu_encoding(cg::SplitEncoding::Version3),"output","workspace_done"};

void test_displacement() {
    const auto workspace=cg::emit_workspace_address(output,layout,scratch);
    assert(workspace.descriptor_d.first==output.d.first && workspace.descriptor_c.first==output.c.first);

    constexpr std::uint64_t base=0xfffffff0, batch_pitch=256, split_pitch=512;
    const auto address=[&](unsigned batch,unsigned index,unsigned count) {
        Machine machine;
        const auto base_for_batch=base+batch*batch_pitch;
        machine.pair(workspace.descriptor_d,base_for_batch);
        machine.pair(workspace.descriptor_c,0x12345678);
        machine.regs[workspace.descriptor_d.first+2]=0xfffff000;
        machine.regs[workspace.descriptor_d.first+3]=0x20000;
        // A 16-by-4 output has column stride 16. Each batch has 64 elements.
        machine.regs[66]=16;
        machine.regs[67]=4;
        machine.regs[68]=2;
        machine.regs[69]=16;
        machine.regs[70]=64;
        machine.regs[layout.packed_gsu.reg.first]=count | layout.encoding.round_robin_workgroups
            | layout.encoding.coalesced_k | 0x3000;
        machine.regs[layout.split_index.reg.first]=index;
        machine.run(workspace.instructions.instructions);
        assert(machine.pair(workspace.descriptor_c)==0x12345678);
        assert(machine.regs[workspace.descriptor_d.first+2]==0xfffff000);
        assert(machine.regs[workspace.descriptor_d.first+3]==0x20000);
        return machine.pair(workspace.descriptor_d);
    };
    // An unrelated stale split index must not change the direct output address.
    assert(address(1,99,1)==base+batch_pitch);
    std::array<std::uint64_t,4> starts{};
    for(unsigned split=0;split<2;++split)
        for(unsigned batch=0;batch<2;++batch) {
            const auto start=address(batch,split,2);
            assert(start==base+batch*batch_pitch+split*split_pitch);
            starts[split*2+batch]=start;
        }
    const auto disjoint=[](const auto& ranges) {
        for(std::size_t i=1;i<ranges.size();++i)
            if(ranges[i-1]+batch_pitch>ranges[i]) return false;
        return true;
    };
    assert(disjoint(starts));
    starts[2]=address(0,0,2);
    assert(!disjoint(starts));
}

void test_bindings() {
    const cg::WorkspaceAddressRegisters overlapped{cg::s(output.d.first,2),scratch.products_pair};
    try {
        (void)cg::emit_workspace_address(output,layout,overlapped);
        assert(false && "scratch overwrote the live descriptor base");
    } catch(const std::invalid_argument&) {}
}
}

int main() {
    test_displacement();
    test_bindings();
}
