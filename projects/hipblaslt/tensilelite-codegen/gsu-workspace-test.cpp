// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "workspace-test-model.hpp"

#include <cassert>

namespace {

namespace c=tensilelite::codegen;
using c::s;
using c::v;

using Machine=tensilelite::test::WorkspaceMachine;
using Exit=tensilelite::test::WorkspaceExit;

constexpr c::WorkspacePartition partition{{"GSU",s(46)},{"SplitIndex",s(6,2)},
    {"MappedM",s(2)},{"MappedN",s(3)},{"Batch",s(4)}};
constexpr c::WorkspaceLayout layout{{"C",s(20,4)},{"D",s(16,4)},{"Free",s(24,3)},
    {"CStrideN",s(44)},{"CStrideB",s(45)},4,"workspace_address_direct",{"retire_bpe","retire_c"}};
constexpr c::WorkspaceAddressRegisters address_regs{s(72,2),s(74,2)};
constexpr c::WorkspaceStoreInputs input{{"M",s(24)},{"N",s(25)},{"TilesM",s(14)},{"TilesN",s(15)},
    layout.stride_c_n,{"DStrideN",s(42)},{"OOB",0xfffff000},
    {"workspace_store_direct","partial","partial_factor","normal","normal_end","edge_m","edge_n","partial_end","kernel_end"},
    {"retire_scale","retire_scale_srd"}};
// Noncanonical VGPR and AGPR assignments prove the emitter uses its bindings.
constexpr c::WorkspaceStoreRegisters store_regs{{v(30),v(31),v(32),v(33)},s(8),s(12),
    s(28,2),s(58,2),s(62,2),s(30),v(37),v(39,2),v(36),v(39,2),v(37,2),{"Copies",v(30,11)}};
constexpr c::AccumulatorRange acc{8,4};

template<class Error,class F>
void rejects(F&& run) {
    bool rejected=false;
    try { run(); }
    catch (const Error&) { rejected=true; }
    assert(rejected);
}

void range_cases() {
    const std::array mock{
        c::checked_workspace_tile({0,1024,256},0,0,0,128),
        c::checked_workspace_tile({0,1024,256},0,1,0,128),
        c::checked_workspace_tile({0,1024,256},1,0,0,128),
        c::checked_workspace_tile({0,1024,256},1,1,0,128)};
    assert(mock[3].begin==1280 && mock[3].end==1408);
    for (unsigned i=0;i<mock.size();++i)
        for (unsigned j=0;j<i;++j) assert(!mock[i].overlaps(mock[j]));

    constexpr c::WorkspaceBytePitches host{0x500000,8192,16384};
    const auto a=c::checked_workspace_tile(host,1,1,0,8192);
    const auto mismatch=c::checked_workspace_tile(host,1,0,0,8192);
    assert(a.begin==0x506000 && a.end==0x508000 && !a.overlaps(mismatch));
    assert(mismatch.overlaps(c::checked_workspace_tile(host,1,0,0,8192)));
    assert(c::checked_workspace_split_offset({64,32,2},{64,2048},1,4)==16384);
    assert(c::checked_workspace_split_offset({33,34,2},{33,1122},1,4)==8976);
    rejects<std::overflow_error>([] {
        (void)c::checked_workspace_tile({std::numeric_limits<std::uint64_t>::max()-127,1024,256},0,0,0,128);
    });
    rejects<std::overflow_error>([] {
        (void)c::checked_workspace_split_offset({8,0xffffffff,2},{64,2048},2,4);
    });
    rejects<std::invalid_argument>([] { (void)c::checked_workspace_split_offset({0,32,2},{64,2048},1,4); });
}

void emitted_cases() {
    const auto slice=c::emit_workspace_address(partition,layout,address_regs);
    const auto store=c::emit_workspace_store(slice,acc,input,store_regs);
    const auto run=[&](unsigned count,unsigned index,std::uint64_t d_base,bool edge) {
        Machine m;
        m.word(partition.packed_gsu.range)=0x2220c000|count;
        m.word(partition.index_pair.range)=index;
        m.word(partition.index_pair.range.part(1))=103; // Not part of the split index.
        m.word(partition.x.range)=edge ? 1 : 0;
        m.word(partition.y.range)=edge ? 1 : 0;
        m.word(partition.batch.range)=1;
        m.word(layout.free_sizes.range.part(0))=edge ? 33 : 64;
        m.word(layout.free_sizes.range.part(1))=edge ? 34 : 32;
        m.word(layout.free_sizes.range.part(2))=2;
        m.word(layout.stride_c_n.range)=edge ? 33 : 64;
        m.word(layout.stride_c_batch.range)=edge ? 1122 : 2048;
        m.word(input.stride_d_n.range)=edge ? 33 : 64;
        m.word(input.tiles_x.range)=2;
        m.word(input.tiles_y.range)=edge ? 2 : 1;
        m.word(store_regs.lane.m)=edge ? 32 : 0;
        m.word(store_regs.lane.n)=edge ? 32 : 0;
        m.write(s(16,2),d_base);
        m.word(s(18))=0xfffff000;
        m.word(s(19))=0x20000;
        m.write(s(20,2),0xabcdef);
        assert(m.run(slice.instructions,acc)==Exit::fallthrough);
        const auto after_address=m.read(s(16,2));
        assert(m.read(s(20,2))==0xabcdef && m.word(s(18))==0xfffff000 && m.word(s(19))==0x20000);
        assert(m.run(store,acc,input.labels.split_one,input.labels.kernel_end)==
            (count==1 ? Exit::final_epilogue : Exit::kernel_end));
        assert(m.read(s(20,2))==0xabcdef && m.word(s(18))==0xfffff000 && m.word(s(19))==0x20000);
        if (count==1) assert(m.read(s(16,2))==d_base && m.stores.empty());
        return std::pair{after_address,std::move(m)};
    };

    const auto [direct_base,direct]=run(1,0,0x402400,false);
    assert(direct_base==0x402400 && direct.stores.empty());
    const auto [carry,first]=run(2,1,0x1fffff000,false);
    assert(carry==0x200003000 && first.clipped==0 && first.stores.size()==4);
    for (unsigned i=0;i<4;++i)
        assert((first.stores[i]==std::pair{carry+i*256,first.accumulators[i]}));
    const auto [edge_offset,edge]=run(2,1,0x502208,true);
    assert(edge_offset==0x500000+17688 && edge.clipped==2 && edge.stores.size()==2);
    assert(edge.stores[0].first==0x500000+17816 && edge.stores[1].first==0x500000+17948);
    assert(edge.stores[0].second==edge.accumulators[0] && edge.stores[1].second==edge.accumulators[1]);

    const auto [base0,split0]=run(2,0,0x500000,false);
    const auto [base1,split1]=run(2,1,0x500000,false);
    const auto [mutated_base,mutated]=run(2,0,0x500000,false); // Feed split 0's index to split 1.
    assert(base1-base0==16384 && split1.stores[0].first!=split0.stores[0].first);
    assert(mutated_base==base0 && mutated.stores==split0.stores);
}

void binding_cases() {
    rejects<std::invalid_argument>([] {
        (void)c::emit_workspace_address(partition,layout,{layout.d_descriptor.range.part(0),s(74,2)});
    });
    rejects<std::invalid_argument>([] {
        (void)c::emit_workspace_address(partition,layout,{s(72,2),s(72,2)});
    });
    const auto slice=c::emit_workspace_address(partition,layout,address_regs);
    rejects<std::invalid_argument>([&] {
        (void)c::emit_workspace_store(slice,{8,2},input,store_regs);
    });
    rejects<std::invalid_argument>([&] {
        auto bad=store_regs;
        bad.split_count=slice.c_descriptor.range.part(0); // Clobbers C before split-one fallthrough.
        (void)c::emit_workspace_store(slice,acc,input,bad);
    });
    rejects<std::invalid_argument>([&] {
        auto bad=store_regs;
        bad.edge_oob=bad.lane.m;
        (void)c::emit_workspace_store(slice,acc,input,bad);
    });
}

void narrow_edge_cases() {
    const auto slice=c::emit_workspace_address(partition,layout,{s(76,2),s(78,2)});
    auto narrow=input;
    narrow.tile={32,16};
    const auto store=c::emit_workspace_store(slice,acc,narrow,store_regs);
    const auto run=[&](unsigned n,unsigned tiles_n,unsigned wg_n,unsigned lane_n) {
        Machine m;
        m.word(partition.packed_gsu.range)=2;
        m.word(partition.x.range)=1;
        m.word(partition.y.range)=wg_n;
        m.word(narrow.m.range)=64;
        m.word(narrow.n.range)=n;
        m.word(narrow.tiles_x.range)=2;
        m.word(narrow.tiles_y.range)=tiles_n;
        m.word(narrow.stride_c_n.range)=64;
        m.word(narrow.stride_d_n.range)=64;
        m.word(store_regs.lane.m)=32;
        m.word(store_regs.lane.n)=lane_n;
        m.write(s(16,2),0x500000); // Workspace tile base after descriptor adjustment.
        m.word(s(18))=0xfffff000;
        assert(m.run(store,acc,narrow.labels.split_one,narrow.labels.kernel_end)==Exit::kernel_end);
        return m;
    };
    auto full=run(48,3,2,32);
    auto before_edge=run(17,2,0,0);
    auto edge=run(17,2,1,16);
    // Nonedge stores advance the descriptor; the edge arm uses individual offsets.
    assert(full.clipped==0 && full.stores.size()==4 && full.read(s(16,2))==0x500300);
    assert(before_edge.clipped==0 && before_edge.stores.size()==4 && before_edge.read(s(16,2))==0x500300);
    assert(edge.clipped==3 && edge.stores.size()==1 && edge.read(s(16,2))==0x500000);
    assert((edge.stores[0]==std::pair<std::uint64_t,std::uint32_t>{0x500080,edge.accumulators[0]}));
}

} // namespace

int main() {
    range_cases();
    emitted_cases();
    binding_cases();
    narrow_edge_cases();
}
