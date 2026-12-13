// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "workspace-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

namespace c=tensilelite::codegen;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;

using instruction_machine=tensilelite::test::workspace_machine;
using exit=tensilelite::test::workspace_exit;

constexpr c::workspace_partition_info partition{{"GSU",make_scalar_register_operand(register_index{46})},{"SplitIndex",make_scalar_register_operand(register_index{6},register_count{2})},
    {"MappedM",make_scalar_register_operand(register_index{2})},{"MappedN",make_scalar_register_operand(register_index{3})},{"Batch",make_scalar_register_operand(register_index{4})}};
constexpr c::workspace_layout layout{{"C",make_scalar_register_operand(register_index{20},register_count{4})},{"D",make_scalar_register_operand(register_index{16},register_count{4})},{"Free",make_scalar_register_operand(register_index{24},register_count{3})},
    {"CStrideN",make_scalar_register_operand(register_index{44})},{"CStrideB",make_scalar_register_operand(register_index{45})},4,"workspace_address_direct",{"retire_bpe","retire_c"}};
constexpr c::workspace_address_registers address_regs{make_scalar_register_operand(register_index{72},register_count{2}),make_scalar_register_operand(register_index{74},register_count{2})};
constexpr c::workspace_store_inputs input{{"M",make_scalar_register_operand(register_index{24})},{"N",make_scalar_register_operand(register_index{25})},{"TilesM",make_scalar_register_operand(register_index{14})},{"TilesN",make_scalar_register_operand(register_index{15})},
    layout.stride_c_n,{"DStrideN",make_scalar_register_operand(register_index{42})},{"OOB",0xfffff000},
    {"workspace_store_direct","partial","partial_factor","normal","normal_end","edge_m","edge_n","partial_end","kernel_end"},
    {"retire_scale","retire_scale_srd"}};
// Noncanonical VGPR and AGPR assignments prove the emitter uses its bindings.
constexpr c::workspace_store_registers store_regs{{make_vector_register_operand(register_index{30}),make_vector_register_operand(register_index{31}),make_vector_register_operand(register_index{32}),make_vector_register_operand(register_index{33})},make_scalar_register_operand(register_index{8}),make_scalar_register_operand(register_index{12}),
    make_scalar_register_operand(register_index{28},register_count{2}),make_scalar_register_operand(register_index{58},register_count{2}),make_scalar_register_operand(register_index{62},register_count{2}),make_scalar_register_operand(register_index{30}),make_vector_register_operand(register_index{37}),make_vector_register_operand(register_index{39},register_count{2}),make_vector_register_operand(register_index{36}),make_vector_register_operand(register_index{39},register_count{2}),make_vector_register_operand(register_index{37},register_count{2}),{"Copies",make_vector_register_operand(register_index{30},register_count{11})}};
constexpr c::accumulator_range acc{8,4};

TEST_CASE("GSU workspace ranges honor split pitches and reject invalid sizes") {
    const std::array mock{
        c::checked_workspace_tile({0,1024,256},0,0,0,128),
        c::checked_workspace_tile({0,1024,256},0,1,0,128),
        c::checked_workspace_tile({0,1024,256},1,0,0,128),
        c::checked_workspace_tile({0,1024,256},1,1,0,128)};
    REQUIRE((mock[3].begin==1280 && mock[3].end==1408));
    for (unsigned i=0;i<mock.size();++i)
        for (unsigned j=0;j<i;++j) REQUIRE(!mock[i].overlaps(mock[j]));

    constexpr c::workspace_byte_pitches host{0x500000,8192,16384};
    const auto a=c::checked_workspace_tile(host,1,1,0,8192);
    const auto mismatch=c::checked_workspace_tile(host,1,0,0,8192);
    REQUIRE((a.begin==0x506000 && a.end==0x508000 && !a.overlaps(mismatch)));
    REQUIRE(mismatch.overlaps(c::checked_workspace_tile(host,1,0,0,8192)));
    REQUIRE(c::checked_workspace_split_offset({64,32,2},{64,2048},1,4)==16384);
    REQUIRE(c::checked_workspace_split_offset({33,34,2},{33,1122},1,4)==8976);
    REQUIRE_THROWS_AS(c::checked_workspace_tile(
        {std::numeric_limits<std::uint64_t>::max()-127,1024,256},0,0,0,128),std::overflow_error);
    REQUIRE_THROWS_AS(c::checked_workspace_split_offset({8,0xffffffff,2},{64,2048},2,4),std::overflow_error);
    REQUIRE_THROWS_AS(c::checked_workspace_split_offset({0,32,2},{64,2048},1,4),std::invalid_argument);
}

TEST_CASE("GSU stores select direct or split workspace and mask edge lanes") {
    const auto slice=c::emit_workspace_address(partition,layout,address_regs);
    const auto store=c::emit_workspace_store(slice,acc,input,store_regs);
    const auto run=[&](unsigned count,unsigned index,std::uint64_t d_base,bool edge) {
        instruction_machine m;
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
        m.write(make_scalar_register_operand(register_index{16},register_count{2}),d_base);
        m.word(make_scalar_register_operand(register_index{18}))=0xfffff000;
        m.word(make_scalar_register_operand(register_index{19}))=0x20000;
        m.write(make_scalar_register_operand(register_index{20},register_count{2}),0xabcdef);
        REQUIRE(m.run(slice.instructions,acc)==exit::fallthrough);
        const auto after_address=m.read(make_scalar_register_operand(register_index{16},register_count{2}));
        REQUIRE((m.read(make_scalar_register_operand(register_index{20},register_count{2}))==0xabcdef && m.word(make_scalar_register_operand(register_index{18}))==0xfffff000 && m.word(make_scalar_register_operand(register_index{19}))==0x20000));
        REQUIRE(m.run(store,acc,input.labels.split_one,input.labels.kernel_end)==
            (count==1 ? exit::final_epilogue : exit::kernel_end));
        REQUIRE((m.read(make_scalar_register_operand(register_index{20},register_count{2}))==0xabcdef && m.word(make_scalar_register_operand(register_index{18}))==0xfffff000 && m.word(make_scalar_register_operand(register_index{19}))==0x20000));
        if (count==1) REQUIRE((m.read(make_scalar_register_operand(register_index{16},register_count{2}))==d_base && m.stores.empty()));
        return std::pair{after_address,std::move(m)};
    };

    const auto [direct_base,direct]=run(1,0,0x402400,false);
    REQUIRE((direct_base==0x402400 && direct.stores.empty()));
    const auto [carry,first]=run(2,1,0x1fffff000,false);
    REQUIRE((carry==0x200003000 && first.clipped==0 && first.stores.size()==4));
    for (unsigned i=0;i<4;++i)
        REQUIRE((first.stores[i]==std::pair{carry+i*256,first.accumulators[i]}));
    const auto [edge_offset,edge]=run(2,1,0x502208,true);
    REQUIRE((edge_offset==0x500000+17688 && edge.clipped==2 && edge.stores.size()==2));
    REQUIRE((edge.stores[0].first==0x500000+17816 && edge.stores[1].first==0x500000+17948));
    REQUIRE((edge.stores[0].second==edge.accumulators[0] && edge.stores[1].second==edge.accumulators[1]));

    const auto [base0,split0]=run(2,0,0x500000,false);
    const auto [base1,split1]=run(2,1,0x500000,false);
    const auto [mutated_base,mutated]=run(2,0,0x500000,false); // Feed split 0's index to split 1.
    REQUIRE((base1-base0==16384 && split1.stores[0].first!=split0.stores[0].first));
    REQUIRE((mutated_base==base0 && mutated.stores==split0.stores));
}

TEST_CASE("GSU workspace emitters reject incompatible register bindings") {
    REQUIRE_THROWS_AS(c::emit_workspace_address(partition,layout,{layout.d_descriptor.range.part(0),make_scalar_register_operand(register_index{74},register_count{2})}),
        std::invalid_argument);
    REQUIRE_THROWS_AS(c::emit_workspace_address(partition,layout,{make_scalar_register_operand(register_index{72},register_count{2}),make_scalar_register_operand(register_index{72},register_count{2})}),std::invalid_argument);
    const auto slice=c::emit_workspace_address(partition,layout,address_regs);
    REQUIRE_THROWS_AS(c::emit_workspace_store(slice,{8,2},input,store_regs),std::invalid_argument);
    auto bad=store_regs;
    bad.split_count=slice.c_descriptor.range.part(0); // Clobbers C before split-one fallthrough.
    REQUIRE_THROWS_AS(c::emit_workspace_store(slice,acc,input,bad),std::invalid_argument);
    bad=store_regs;
    bad.edge_oob=bad.lane.m;
    REQUIRE_THROWS_AS(c::emit_workspace_store(slice,acc,input,bad),std::invalid_argument);
}

TEST_CASE("GSU workspace stores honor a 32x16 tile at the N boundary") {
    const auto slice=c::emit_workspace_address(partition,layout,{make_scalar_register_operand(register_index{76},register_count{2}),make_scalar_register_operand(register_index{78},register_count{2})});
    auto narrow=input;
    narrow.tile={32,16};
    const auto store=c::emit_workspace_store(slice,acc,narrow,store_regs);
    const auto run=[&](unsigned n,unsigned tiles_n,unsigned wg_n,unsigned lane_n) {
        instruction_machine m;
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
        m.write(make_scalar_register_operand(register_index{16},register_count{2}),0x500000); // Workspace tile base after descriptor adjustment.
        m.word(make_scalar_register_operand(register_index{18}))=0xfffff000;
        REQUIRE(m.run(store,acc,narrow.labels.split_one,narrow.labels.kernel_end)==exit::kernel_end);
        return m;
    };
    auto full=run(48,3,2,32);
    auto before_edge=run(17,2,0,0);
    auto edge=run(17,2,1,16);
    // Nonedge stores advance the descriptor; the edge arm uses individual offsets.
    REQUIRE((full.clipped==0 && full.stores.size()==4 && full.read(make_scalar_register_operand(register_index{16},register_count{2}))==0x500300));
    REQUIRE((before_edge.clipped==0 && before_edge.stores.size()==4 && before_edge.read(make_scalar_register_operand(register_index{16},register_count{2}))==0x500300));
    REQUIRE((edge.clipped==3 && edge.stores.size()==1 && edge.read(make_scalar_register_operand(register_index{16},register_count{2}))==0x500000));
    REQUIRE((edge.stores[0]==std::pair<std::uint64_t,std::uint32_t>{0x500080,edge.accumulators[0]}));
}

} // namespace
