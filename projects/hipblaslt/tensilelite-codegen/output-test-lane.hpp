// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "app/k0-output-setup.hpp"
#include "batch-test-machine.hpp"

namespace tensilelite::codegen::output_test {

inline constexpr unsigned stride_d=80,stride_c=73;
inline constexpr std::uint64_t d_base=0xfffffff8,c_base=0x1fffffffc;
inline constexpr std::array accumulator_values{-1.0f,0.0f,1.0f,2.0f};

struct Bindings {
    RoutedFields fields;
    MappedTile tile;
    OutputSetup setup;
};

inline Bindings make_bindings() {
    const auto entry=emit_kernel_entry(k0::entry_inputs(),k0::entry_registers).bindings;
    const auto route=k0::emit_grouped_route(entry);
    const auto fields=route.packed_arguments.fields;
    const auto grid=k0::emit_launch_grid(entry,route.selected,fields);
    auto split=k0::emit_split_partition(grid.ordinary,entry,fields,{s(16,2),s(18,2),s(20),v(12)});
    const OutputBatchAddresses descriptors{{},k0::output_batch_registers.srd_c,k0::output_batch_registers.srd_d};
    constexpr AccumulatorRange accumulators{8,4};
    auto setup=k0::emit_output_setup(accumulators,descriptors,split.tile,fields,entry,OutputSetupRoute::Ordinary);
    return {fields,std::move(split.tile),std::move(setup)};
}

struct Lane {
    unsigned m,n,x,y;
};

inline Machine make_lane(const Bindings& bindings,Lane lane,unsigned activation,std::uint32_t beta_bits,
                         float scale=0.5f) {
    const auto& [fields,tile,setup]=bindings;
    const unsigned tile_x=lane.x/32,tile_y=lane.y/32;
    Machine machine;
    machine.regs[fields.m.first]=lane.m;
    machine.regs[fields.n.first]=lane.n;
    machine.regs[fields.stride_d0.first]=stride_d;
    machine.regs[fields.stride_c0.first]=stride_c;
    machine.regs[fields.alpha.first]=std::bit_cast<std::uint32_t>(2.0f);
    machine.regs[fields.beta.first]=beta_bits;
    machine.regs[tile.x.first]=tile_x;
    machine.regs[tile.y.first]=tile_y;
    machine.regs[k0::tile_counts[0].first]=(lane.m+31)/32;
    machine.regs[k0::tile_counts[1].first]=(lane.n+31)/32;
    machine.regs[setup.epilogue.activation_type.reg.first]=activation;
    machine.regs[setup.epilogue.activation_alpha.reg.first]=std::bit_cast<std::uint32_t>(-0.5f);
    machine.regs[setup.epilogue.activation_beta.reg.first]=std::bit_cast<std::uint32_t>(1.25f);
    const unsigned local_x=lane.x%32,local_y=lane.y%32;
    assert(local_y%4==0);
    const unsigned serial=(local_y/16)*128+(local_x/16)*64+(local_y%16)/4*16+local_x%16;
    machine.vector_regs[k0::entry_registers.serial.first]=serial;
    machine.run(setup.store.instructions);
    assert(machine.vector_regs[setup.store.coordinates[0].first]==lane.x);
    assert(machine.vector_regs[setup.store.coordinates[1].first]==lane.y);
    machine.pair(setup.descriptor_d,d_base+4*tile_y*32*stride_d);
    machine.pair(setup.descriptor_c,c_base+4*tile_y*32*stride_c);
    machine.regs[setup.descriptor_d.part(2).first]=0xfffff000;
    machine.regs[setup.descriptor_c.part(2).first]=0xfffff000;
    const unsigned bias_index=(lane.x%32)*4;
    machine.lds[bias_index]=std::bit_cast<std::uint32_t>(-0.25f);
    machine.lds[1024+bias_index]=std::bit_cast<std::uint32_t>(scale);
    for(unsigned i=0;i<accumulator_values.size();++i)
        machine.accumulator_regs[setup.accumulators.first+i]=std::bit_cast<std::uint32_t>(accumulator_values[i]);
    return machine;
}

inline void expect_stores(const Machine& machine,Lane lane,std::span<const float> values) {
    assert(machine.loads==0 && machine.stores.size()==values.size());
    for(unsigned i=0;i<values.size();++i) {
        const auto [address,bits]=machine.stores[i];
        assert(address==d_base+4*(lane.x+(lane.y+i)*stride_d));
        assert(std::abs(std::bit_cast<float>(bits)-values[i])<0.0001f);
    }
}

} // namespace tensilelite::codegen::output_test
