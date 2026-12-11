// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "batch-test-machine.hpp"
#include "workspace-address.hpp"

#include <cassert>
#include <iostream>
#include <sstream>

namespace cg=tensilelite::codegen;

namespace {
void check_batches() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    auto route=cg::k0::emit_grouped_route(entry).packed_arguments;
    route.route=cg::ArgumentRoute::Ordinary;
    const auto output=cg::k0::emit_k0_output_batch(route,entry);
    const auto& fields=route.fields;
    Machine common;
    common.regs[entry.split_config.first]=1;
    common.regs[entry.workgroups.part(2).first]=3;
    common.regs[8]=common.regs[9]=2;
    common.pair(entry.kernarg,0x3000);
    common.pair(fields.c,0x2000);
    common.pair(fields.d,0x4000);
    common.regs[fields.stride_c1.first]=6;
    common.regs[fields.stride_d1.first]=5;
    auto strided=common;
    strided.run(output.instructions);
    assert(strided.pair(output.c)==0x2048 && strided.pair(output.d)==0x403c && strided.loads==0);
    std::cout<<"strided-batch-addresses\n";

    std::ostringstream text;
    text<<output.instructions.instructions;
    assert(text.str().find("s_load_dwordx2 s[72:73], s[72:73], 0\n"
                           "  s_waitcnt lgkmcnt(0)\n"
                           "  s_add_u32 s20, s20, s72\n")!=std::string::npos);
    static_assert(cg::pointer_array_slot_displacement(0x20000000)==0);
    for(unsigned index:{3u,0x20000000u}) {
        auto pointer=common;
        pointer.regs[entry.workgroups.part(2).first]=index;
        pointer.regs[entry.argument_type.first]=3;
        pointer.pair(fields.c,0x1000);
        const unsigned slot=index==3?0x18:0;
        pointer.memory={{0x1000+slot,0x2000},{0x4000+slot,0x5000},{0x3084,16},{0x307c,20}};
        pointer.run(output.instructions);
        assert(pointer.pair(output.c)==0x2010 && pointer.pair(output.d)==0x5014 && pointer.loads==4);
    }
    std::cout<<"pointer-array-c-d-addresses\n";
}

void check_split_workspace() {
    const cg::OutputBatchAddresses output{{},cg::s(52,4),cg::s(56,4)};
    const cg::WorkspaceAddressInputs inputs{{cg::s(64),"packed"},{cg::s(65),"split"},
        {cg::s(66),cg::s(67),cg::s(68)},{{{cg::s(69),"leading"},{cg::s(70),"batch_stride"}}},
        2,cg::gsu_encoding(cg::SplitEncoding::Version3),"output","workspace_done"};
    const auto slice=cg::emit_workspace_address(output,inputs,{cg::s(60,2),cg::s(62,2)});
    const auto address=[&](unsigned index) {
        Machine machine;
        machine.pair(output.d,1024);
        machine.regs[64]=2;
        machine.regs[65]=index;
        machine.regs[66]=32;
        machine.regs[67]=1;
        machine.regs[68]=2;
        machine.regs[69]=machine.regs[70]=32;
        machine.run(slice.instructions);
        return machine.pair(slice.descriptor_d);
    };
    const auto disjoint=[](auto first,auto second) { return first+128<=second; };
    assert(address(0)==1024 && address(1)==1280 && disjoint(address(0),address(1)));
    assert(!disjoint(address(0),address(0)));
    std::cout<<"split-workspace\n";
}
}

int main() {
    check_batches();
    check_split_workspace();
}
