// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-workspace.hpp"
#include "batch-test-machine.hpp"
#include "probe.hpp"

namespace {
namespace cg=tensilelite::codegen;

void check_workspace_pipeline(unsigned split_count) {
    constexpr unsigned m=65,n=35,batches=2,extent=32,tiles_x=3,tiles_y=2;
    constexpr std::uint64_t base=0xfffffff0;
    constexpr unsigned element_bytes=4;
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    const auto route=cg::k0::emit_grouped_route(entry);
    auto ordinary=route.packed_arguments;
    ordinary.route=cg::ArgumentRoute::Ordinary;
    const auto& fields=ordinary.fields;
    auto raw=cg::k0::emit_launch_grid(entry,route.selected,fields).ordinary;
    raw.instructions.label(cg::k0::grouped_names().route_join);
    constexpr cg::BatchReadScratch scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};
    const auto partition=cg::k0::emit_split_partition(raw,entry,fields,scratch);
    const auto batch_output=cg::k0::emit_k0_output_batch(ordinary,entry,{partition.tile.y,partition.tile.batch});
    const auto address=cg::k0::emit_workspace_address(partition,fields,batch_output);
    const auto accumulators=cg::reference_probe_accumulators(cg::ComputeProbeMode::batched);
    const auto output=cg::k0::emit_workspace_output(partition,fields,address,accumulators);

    std::vector<bool> written(m*n*batches*split_count);
    unsigned total_stores=0;
    for(unsigned id=0;id<tiles_x*tiles_y*batches*split_count;++id) {
        Machine tile;
        tile.regs[entry.workgroups.part(0).first]=id;
        tile.regs[cg::k0::tile_counts[0].first]=tiles_x;
        tile.regs[cg::k0::tile_counts[1].first]=tiles_y;
        tile.regs[entry.split_config.first]=split_count;
        tile.regs[entry.wgm.first]=2;
        tile.run(raw.instructions.instructions);
        tile.run(partition.coordinates.instructions.instructions);
        tile.run(partition.tile.instructions.instructions);

        // The launch splits the raw Y coordinate first, then maps the remaining tile with WGM=2.
        const auto raw_y=id/tiles_x%(tiles_y*split_count);
        const auto batch=id/(tiles_x*tiles_y*split_count),split=raw_y%split_count;
        const auto linear_tile=(raw_y/split_count)*tiles_x+id%tiles_x;
        const auto x=linear_tile/tiles_y,y=linear_tile%tiles_y;
        assert(tile.regs[partition.coordinates.split_index.first]==split);
        assert(tile.regs[partition.tile.x.first]==x && tile.regs[partition.tile.y.first]==y);
        assert(tile.regs[partition.tile.batch.first]==batch);

        tile.pair(fields.c,base);
        tile.pair(fields.d,base);
        tile.regs[fields.m.first]=m;
        tile.regs[fields.n.first]=n;
        tile.regs[fields.batch_count.first]=batches;
        tile.regs[fields.stride_c0.first]=tile.regs[fields.stride_d0.first]=m;
        tile.regs[fields.stride_c1.first]=tile.regs[fields.stride_d1.first]=m*n;
        tile.regs[cg::k0::output_batch_registers.log2_bytes_c.first]=2;
        tile.regs[cg::k0::output_batch_registers.log2_bytes_d.first]=2;
        tile.run(batch_output.instructions.instructions);
        tile.run(address.instructions.instructions);
        const std::uint64_t plane=(split*batches+batch)*m*n;
        assert(tile.pair(address.descriptor_d)==base+element_bytes*(plane+y*extent*m));

        for(unsigned serial=0;serial<extent*extent/accumulators.width;++serial) {
            auto lane=tile;
            lane.vector_regs[cg::k0::entry_registers.serial.first]=serial;
            for(unsigned i=0;i<accumulators.width;++i)
                lane.accumulator_regs[accumulators.first+i]=0x3f800000+i;
            lane.run(output.coordinates.instructions.instructions);
            // Stop at the return to the rest of the full kernel after partial stores.
            lane.run(output.stores.instructions,false,"s_getpc_b64");
            const auto column=x*extent+(serial/64%2)*16+serial%16;
            const auto first_row=y*extent+(serial/128)*16+(serial%64/16)*4;
            std::vector<std::pair<std::uint64_t,std::uint32_t>> expected;
            if(split_count>1 && column<m)
                for(unsigned i=0;i<accumulators.width && first_row+i<n;++i) {
                    const auto element=plane+(first_row+i)*m+column;
                    assert(!written.at(element));
                    written[element]=true;
                    expected.emplace_back(base+element_bytes*element,0x3f800000+i);
                }
            assert(lane.stores==expected);
            total_stores+=lane.stores.size();
        }
    }
    assert(total_stores==(split_count>1?m*n*batches*split_count:0u));
}
}

int main() {
    check_workspace_pipeline(1);
    check_workspace_pipeline(2);
}
