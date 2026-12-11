// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-beta-zero-output.hpp"
#include "batch-test-machine.hpp"

#include <cassert>

namespace {
namespace cg=tensilelite::codegen;

constexpr cg::Reg exit_register=cg::s(96);
constexpr std::uint32_t normal_exit=1,beta_active_exit=2;
constexpr unsigned stride_d=80,stride_c=73;
constexpr std::uint64_t d_base=0xfffffff8;
constexpr std::array accumulator_values{-1.0f,0.0f,1.0f,2.0f};

struct Program {
    cg::RoutedFields fields;
    cg::MappedTile tile;
    cg::OutputSetup setup;
    cg::ReferenceProgram body;
};

Program make_program() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers).bindings;
    const auto route=cg::k0::emit_grouped_route(entry);
    const auto fields=route.packed_arguments.fields;
    const auto grid=cg::k0::emit_launch_grid(entry,route.selected,fields);
    auto split=cg::k0::emit_split_partition(grid.ordinary,entry,fields,{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)});
    const cg::OutputBatchAddresses descriptors{{},cg::k0::output_batch_registers.srd_c,cg::k0::output_batch_registers.srd_d};
    constexpr cg::AccumulatorRange accumulators{8,4};
    auto setup=cg::k0::emit_output_setup(accumulators,descriptors,split.tile,fields,entry,cg::OutputSetupRoute::Ordinary);
    auto body=cg::k0::emit_beta_zero_output(setup,split.tile,fields);
    for(const auto& node:body.instructions.nodes()) {
        if(const auto* instruction=std::get_if<cg::Instruction>(&node)) {
            const auto& opcode=instruction->opcode;
            assert(!opcode.starts_with("buffer_load") && !opcode.starts_with("flat_load") &&
                   !opcode.starts_with("global_load"));
        }
    }
    // These exits stand in for the next output region and record which branch was reached.
    body.label("label_GW_B1_GSU1");
    body.emit("s_mov_b32",{exit_register,std::int64_t(beta_active_exit)});
    body.emit("s_endpgm",{});
    body.label("label_GW_End_2");
    body.emit("s_mov_b32",{exit_register,std::int64_t(normal_exit)});
    body.emit("s_endpgm",{});
    return {fields,std::move(split.tile),std::move(setup),std::move(body)};
}

struct Lane {
    unsigned m,n,x,y;
};

Machine execute(const Program& program,Lane lane,unsigned activation,std::uint32_t beta_bits) {
    const auto& [fields,tile,setup,body]=program;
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
    machine.regs[cg::k0::tile_counts[0].first]=(lane.m+31)/32;
    machine.regs[cg::k0::tile_counts[1].first]=(lane.n+31)/32;
    machine.regs[setup.epilogue.activation_type.reg.first]=activation;
    machine.regs[setup.epilogue.activation_alpha.reg.first]=std::bit_cast<std::uint32_t>(-0.5f);
    machine.regs[setup.epilogue.activation_beta.reg.first]=std::bit_cast<std::uint32_t>(1.25f);
    const unsigned local_x=lane.x%32,local_y=lane.y%32;
    assert(local_y%4==0);
    const unsigned serial=(local_y/16)*128+(local_x/16)*64+(local_y%16)/4*16+local_x%16;
    machine.vector_regs[cg::k0::entry_registers.serial.first]=serial;
    machine.run(setup.store.instructions);
    assert(machine.vector_regs[setup.store.coordinates[0].first]==lane.x);
    assert(machine.vector_regs[setup.store.coordinates[1].first]==lane.y);
    machine.pair(setup.descriptor_d,d_base+4*tile_y*32*stride_d);
    machine.regs[setup.descriptor_d.part(2).first]=0xfffff000;
    const unsigned bias_index=(lane.x%32)*4;
    machine.lds[bias_index]=std::bit_cast<std::uint32_t>(-0.25f);
    machine.lds[1024+bias_index]=std::bit_cast<std::uint32_t>(0.5f);
    for(unsigned i=0;i<accumulator_values.size();++i)
        machine.accumulator_regs[setup.accumulators.first+i]=std::bit_cast<std::uint32_t>(accumulator_values[i]);
    machine.run(body);
    return machine;
}

void expect_stores(const Machine& machine,Lane lane,std::span<const float> values) {
    assert(machine.regs[exit_register.first]==normal_exit);
    assert(machine.loads==0 && machine.stores.size()==values.size());
    for(unsigned i=0;i<values.size();++i) {
        const auto [address,bits]=machine.stores[i];
        assert(address==d_base+4*(lane.x+(lane.y+i)*stride_d));
        assert(std::abs(std::bit_cast<float>(bits)-values[i])<0.0001f);
    }
}

void check_raw_beta(const Program& program) {
    constexpr Lane interior{65,35,9,4};
    constexpr std::array expected{-1.25f,-0.25f,0.75f,1.75f};
    expect_stores(execute(program,interior,0,0x00000000),interior,expected);
    for(const auto nonzero_beta:{0x80000000u,0x3f800000u}) {
        const auto machine=execute(program,interior,0,nonzero_beta);
        assert(machine.regs[exit_register.first]==beta_active_exit);
        assert(machine.loads==0 && machine.stores.empty());
    }
}

void check_activation_paths(const Program& program) {
    struct Case { unsigned activation; std::array<float,4> values; };
    // These values use alpha=2, scale=0.5 and bias=-0.25 before activation.
    constexpr std::array cases{
        Case{0,{-1.25f,-0.25f,0.75f,1.75f}},
        Case{3,{-0.1322858f,-0.10032465f,0.57996056f,1.67979538f}},
        Case{5,{0.0f,0.0f,0.75f,1.75f}},
        Case{6,{0.22270014f,0.4378235f,0.6791787f,0.8519528f}},
        Case{11,{-0.27837517f,-0.10945587f,0.50938402f,1.4909174f}},
        Case{13,{-0.5f,-0.25f,0.75f,1.25f}},
    };
    for(const auto& test:cases) {
        constexpr Lane interior{65,35,9,4},m_edge{65,35,64,4},n_edge{65,35,9,32},corner{65,35,64,32};
        for(const auto lane:{interior,m_edge})
            expect_stores(execute(program,lane,test.activation,0),lane,test.values);
        for(const auto lane:{n_edge,corner})
            expect_stores(execute(program,lane,test.activation,0),lane,std::span(test.values).first(3));
    }
    constexpr Lane outside_m{65,35,65,4},outside_corner{65,35,65,32},outside_n{65,35,9,36};
    for(const auto lane:{outside_m,outside_corner,outside_n})
        expect_stores(execute(program,lane,0,0),lane,{});
}
} // namespace

int main() {
    const auto program=make_program();
    check_raw_beta(program);
    check_activation_paths(program);
}
