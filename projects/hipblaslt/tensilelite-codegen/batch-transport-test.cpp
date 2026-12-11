// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "batch-test-machine.hpp"

namespace cg=tensilelite::codegen;

Machine make_machine(const cg::RoutedArguments& args,const cg::KernelEntryBindings& entry,
                     unsigned argument_type,unsigned batch) {
    Machine machine;
    machine.regs[entry.argument_type.first]=argument_type;
    machine.regs[entry.split_config.first]=1;
    machine.regs[entry.workgroups.part(2).first]=batch;
    machine.regs[8]=machine.regs[9]=2;
    machine.regs[args.fields.m.first]=32;
    machine.regs[args.fields.n.first]=32;
    machine.regs[args.fields.k.first]=32;
    machine.pair(entry.kernarg,0x3000);
    return machine;
}

int main() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    auto args=cg::k0::emit_grouped_route(entry.bindings).packed_arguments;
    const cg::BatchReadScratch scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};
    assert(!args.batch_byte_offsets);
    const auto grouped=cg::k0::emit_k0_output_batch(args,entry.bindings);
    auto strided=make_machine(args,entry.bindings,1,3);
    strided.regs[args.local_workgroup.first]=3;
    strided.pair(args.fields.c,0x2000);
    strided.regs[args.fields.stride_c1.first]=6;
    strided.run(grouped.instructions.instructions);
    assert(strided.pair(grouped.c)==0x2048 && strided.loads==0);

    args.route=cg::ArgumentRoute::Ordinary;
    const auto batch=cg::k0::emit_batch_addresses(args,entry.bindings,scratch);
    const auto c=batch.descriptors[2];
    constexpr auto offsets=cg::k0::output_batch_pointer_offsets(cg::s(0,2));
    static_assert(offsets.c.offset==132 && offsets.d.offset==124);
    static_assert(cg::pointer_array_slot_displacement(0x20000001)==8);
    for(const auto beta:{0u,0x3f800000u}) {
        for(const auto index:{3u,0x20000001u}) {
            auto machine=make_machine(args,entry.bindings,3,index);
            machine.pair(args.fields.c,0x1000);
            machine.pair(args.fields.d,0x4000);
            machine.regs[args.fields.beta.first]=beta;
            const auto slot=index==3?0x18:8;
            machine.memory={{0x1000+slot,0x2000},{0x4000+slot,0x5000},{0x3084,16},{0x307c,20}};
            machine.run(batch.programs[4].instructions);
            assert(machine.pair(c)==0x2010 && machine.pair(batch.descriptors[3])==0x5014);
            assert(machine.loads==4);
        }
    }

    const auto alpha_guard=cg::emit_alpha_zero_guard(args.fields.alpha,args.fields.k,
        "label_AlphaNonZero",cg::WavefrontSize::wave64);
    const std::array read_cases{
        std::pair{args.fields.a,0x308c},std::pair{args.fields.b,0x3094},
    };
    for(std::size_t i=0;i<read_cases.size();++i) {
        const auto& address_instructions=batch.programs[i+2].instructions;
        for(const auto alpha:{0u,0x80000000u,0x3f800000u}) {
            auto machine=make_machine(args,entry.bindings,3,3);
            machine.regs[args.fields.alpha.first]=alpha;
            if(alpha==0x3f800000u) machine.regs[args.fields.k.first]=0;
            machine.run(alpha_guard);
            machine.run(address_instructions,true);
            assert(machine.regs[args.fields.k.first]==0 && machine.loads==0);
        }

        auto active=make_machine(args,entry.bindings,3,3);
        active.regs[args.fields.alpha.first]=0x3f800000;
        active.pair(read_cases[i].first,0x1000);
        active.memory={{0x1018,0x2000},{read_cases[i].second,16}};
        active.run(alpha_guard);
        active.run(address_instructions,true);
        assert(active.loads==2 && active.pair(batch.descriptors[i])==0x200e);
    }
}
