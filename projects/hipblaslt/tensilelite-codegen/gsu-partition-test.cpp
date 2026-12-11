// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-gsu.hpp"
#include "batch-test-machine.hpp"

namespace {
namespace cg=tensilelite::codegen;

constexpr cg::BatchReadScratch address_scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};
constexpr unsigned tiles_x=3,tiles_y=3,depth=32;

struct PartitionTest {
    cg::KernelEntryBindings entry;
    cg::RoutedArguments ordinary;
    cg::RawGrid raw;
    cg::k0::SplitPartition partition;
};

PartitionTest launch_test() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    auto route=cg::k0::emit_grouped_route(entry);
    auto ordinary=std::move(route.packed_arguments);
    ordinary.route=cg::ArgumentRoute::Ordinary;
    auto raw=cg::k0::emit_launch_grid(entry,route.selected,ordinary.fields).ordinary;
    raw.instructions.label(cg::k0::grouped_names().route_join);
    auto partition=cg::k0::emit_split_partition(raw,entry,ordinary.fields,address_scratch);
    return {entry,std::move(ordinary),std::move(raw),std::move(partition)};
}

Machine launch(const PartitionTest& test,unsigned packed,unsigned raw_y,unsigned x,unsigned batch,
               unsigned k,unsigned mapping=1) {
    Machine machine;
    const auto count=packed&0xfffu;
    machine.regs[test.entry.workgroups.part(0).first]=tiles_x*(tiles_y*count*batch+raw_y)+x;
    machine.regs[cg::k0::tile_counts[0].first]=tiles_x;
    machine.regs[cg::k0::tile_counts[1].first]=tiles_y;
    machine.regs[test.entry.split_config.first]=packed;
    machine.regs[test.entry.wgm.first]=mapping;
    machine.regs[test.ordinary.fields.k.first]=k;
    machine.regs[test.ordinary.fields.stride_b0.first]=3;
    machine.run(test.raw.instructions.instructions);
    assert(machine.regs[test.raw.raw_y.first]==raw_y && machine.regs[test.raw.raw_x.first]==x);
    assert(machine.regs[test.raw.batch.first]==batch);
    machine.run(test.partition.coordinates.instructions.instructions);
    assert(machine.regs[test.partition.tile.batch.first]==batch);
    return machine;
}

void check_same_raw_y(const PartitionTest& test) {
    const auto& part=test.partition;
    for(unsigned k_mode:{0u,0x8000u}) {
        auto interleaved=launch(test,2|k_mode,1,1,2,393);
        auto round_robin=launch(test,2|0x4000u|k_mode,1,1,2,393);
        assert(interleaved.regs[part.coordinates.split_index.first]==1);
        assert(interleaved.regs[part.coordinates.normalized_y.reg.first]==0);
        assert(round_robin.regs[part.coordinates.split_index.first]==0);
        assert(round_robin.regs[part.coordinates.normalized_y.reg.first]==1);
    }
}

void check_partition(const PartitionTest& test,unsigned full,unsigned tail,unsigned count,
                     bool round_robin,bool coalesced) {
    const auto packed=count|0x1000u|(round_robin?0x4000u:0u)|(coalesced?0x8000u:0u);
    const auto& part=test.partition;
    const unsigned quotient=full/count,remainder=full%count;
    const unsigned tail_owner=coalesced && quotient!=0?count-1:remainder;
    unsigned owners=0;
    std::vector<bool> seen(full);
    for(unsigned index=0;index<count;++index) {
        const unsigned raw_y=round_robin?index*tiles_y+1:count+index;
        auto machine=launch(test,packed,raw_y,1,2,full*depth+tail);
        assert(machine.regs[part.coordinates.split_index.first]==index);
        assert(machine.regs[part.coordinates.normalized_y.reg.first]==1);
        machine.run(part.tile.instructions.instructions);
        assert(machine.regs[part.tile.x.first]==1 && machine.regs[part.tile.y.first]==1);
        const auto step=coalesced?1u:count;
        const auto start=coalesced?quotient*index+std::min(index,remainder):index;
        for(const auto& offset:part.read_offsets) {
            machine.run(offset.instructions);
            assert(machine.pair(address_scratch.split_and_address)==start*depth);
        }
        const auto first=machine.pair(address_scratch.split_and_address)/depth;
        machine.run(part.increments.instructions);
        assert(machine.regs[64]==step*depth*2 && machine.regs[65]==step*depth*6);
        const auto actual_step=machine.regs[64]/(depth*2);
        machine.run(part.counts.full_count.instructions);
        const auto local=machine.regs[part.counts.loop_count.first];
        assert(local==quotient+unsigned(index<remainder));
        assert(machine.regs[part.counts.original_loop_count.first]==local);
        for(unsigned i=0;i<local;++i) {
            const auto k=first+i*actual_step;
            assert(k<full && !seen.at(k));
            seen.at(k)=true;
        }
        machine.run(part.counts.tail_count.instructions);
        const auto actual_tail=machine.regs[part.traversal.tail_steps.reg.first];
        assert(actual_tail==(index==tail_owner?tail:0));
        owners+=actual_tail!=0;
    }
    assert(std::ranges::all_of(seen,[](bool value) { return value; }));
    assert(owners==unsigned(tail!=0));
}

void check_stagger_after_mapping(const PartitionTest& test) {
    const auto& part=test.partition;
    auto machine=launch(test,2,1,1,0,12*depth+7,2);
    assert(machine.regs[part.coordinates.split_index.first]==1);
    machine.run(part.tile.instructions.instructions);
    assert(machine.regs[part.tile.x.first]==0 && machine.regs[part.tile.y.first]==1);
    machine.run(part.read_offsets[0].instructions);
    const auto first=machine.pair(address_scratch.split_and_address);
    assert(first==32);
    machine.run(part.increments.instructions);
    machine.run(part.counts.full_count.instructions);
    const auto steps=machine.regs[part.counts.original_loop_count.first];
    assert(steps==6);

    const auto bases=cg::k0::emit_batch_addresses(test.ordinary,test.entry,address_scratch);
    const auto stagger=cg::k0::emit_stagger_traversal(part.tile,bases,part.traversal,part.traversal.consumed_tail_steps);
    constexpr std::uint64_t base=0x100000000ull;
    machine.pair(bases.descriptors[0],base+first*2);
    machine.pair(bases.descriptors[1],2*base+first*6);
    machine.pair(cg::s(56,2),0xffff);
    machine.pair(cg::s(58,2),0xffff);
    machine.regs[cg::k0::entry_registers.stagger.first]=0x2220;
    auto unsplit=machine;
    unsplit.regs[part.counts.original_loop_count.first]=12;
    machine.run(stagger.initialization.instructions);
    unsplit.run(stagger.initialization.instructions);
    assert(machine.regs[stagger.wrap_iteration.reg.first]==2);
    assert(unsplit.regs[stagger.wrap_iteration.reg.first]==6);
    assert(machine.pair(bases.descriptors[0])==base+64);

    constexpr std::array order{1u,3u,5u,7u,9u,11u};
    for(unsigned step=0;step<steps;++step) {
        assert((machine.pair(bases.descriptors[0])-base)/(depth*2)==order.at(step));
        assert((machine.pair(bases.descriptors[1])-2*base)/(depth*6)==order.at(step));
        machine.regs[part.counts.loop_count.first]=step==0?steps:steps-step+1;
        const auto& advance=step==0?stagger.first_prefetch_advance:
            step%2?stagger.first_scheduled_advance:stagger.second_scheduled_advance;
        machine.run(advance.instructions);
    }
}
}

int main() {
    const auto test=launch_test();
    check_same_raw_y(test);
    for(unsigned count:{1u,2u,3u,8u})
        for(unsigned full:{0u,1u,5u,12u,13u})
            for(unsigned tail:{0u,7u})
                for(bool round_robin:{false,true})
                    for(bool coalesced:{false,true})
                        check_partition(test,full,tail,count,round_robin,coalesced);
    check_stagger_after_mapping(test);
}
