// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-assembly.hpp"
#include "app/k1-edge-output.hpp"
#include "app/k1-edge-shift.hpp"
#include "app/k1-grouped.hpp"
#include "app/k1-launch-setup.hpp"
#include "app/k1-output.hpp"
#include "app/k1-preamble.hpp"
#include "app/k1-pre-main.hpp"
#include "app/k1-read-addresses.hpp"
#include "app/k1-reduction.hpp"
#include "app/k1-reduction-tail.hpp"
#include "app/k1-tile-grid.hpp"
#include "batch-test-machine.hpp"

#include <bit>
#include <cassert>
#include <iostream>

namespace cg=tensilelite::codegen;

namespace {
struct Case {
    unsigned lane,remaining,summation;
    std::uint64_t a,b;
};

std::array<std::uint64_t,2> apply_masks(const cg::ReferenceProgram& masks,
                                       const cg::TailReductionRegisters& r,
                                       const cg::TailReductionNames& n,Case input) {
    Machine machine;
    machine.vector_regs[r.serial.first]=input.lane;
    machine.regs[r.loop_count.first]=input.remaining;
    machine.regs[r.summation_size.first]=input.summation;
    machine.pair(r.a.values,0x4444333322221111);
    machine.pair(r.b.values,0x8888777766665555);
    for(const auto& node:masks.instructions.nodes()) {
        const auto* op=std::get_if<cg::Instruction>(&node);
        if(!op) continue;
        const auto& a=op->operands;
        if(op->opcode=="v_cmp_ge_i32" || op->opcode=="v_cmp_lt_i32") {
            const auto x=std::bit_cast<std::int32_t>(machine.read(a[1]));
            const auto y=std::bit_cast<std::int32_t>(machine.read(a[2]));
            machine.pair(std::get<cg::Reg>(a[0]),op->opcode=="v_cmp_ge_i32"?x>=y:x<y);
        } else if(op->opcode=="v_lshlrev_b64") {
            const auto pair=machine.pair(std::get<cg::Reg>(a[2]));
            machine.pair(std::get<cg::Reg>(a[0]),pair<<(machine.read(a[1])&63));
        } else if(op->opcode=="s_cbranch_scc1") {
            assert(std::get<std::string>(a[0])==n.mask_done);
            if(machine.carry) break;
        } else {
            cg::Sequence one;
            if(a.size()==4) one.emit(op->opcode,{a[0],a[1],a[2],a[3]});
            else if(a.size()==3) one.emit(op->opcode,{a[0],a[1],a[2]});
            else {
                assert(a.size()==2);
                one.emit(op->opcode,{a[0],a[1]});
            }
            machine.run(one);
        }
    }
    return {machine.pair(r.a.values),machine.pair(r.b.values)};
}

void check_masks(const cg::TailReductionRegisters& r,const cg::TailReductionNames& n) {
    cg::ReferenceProgram masks;
    cg::emit_tail_masks(masks,r,n);
    constexpr std::array cases{
        Case{0,0,0,0,0},
        Case{0,1,33,0x1111000000000000,0x5555000000000000},
        Case{0,2,34,0x2222111100000000,0x6666555500000000},
        Case{0,3,35,0x3333222211110000,0x7777666655550000},
        Case{16,1,33,0,0},
        Case{16,5,37,0x1111000000000000,0x5555000000000000},
        Case{31,7,39,0x3333222211110000,0x7777666655550000},
        Case{32,7,39,0,0},
        Case{63,16,16,0x4444333322221111,0x8888777766665555},
    };
    for(const auto& input:cases)
        assert((apply_masks(masks,r,n,input)==std::array{input.a,input.b}));
}

void check_stagger(const cg::ReferenceProgram& program,const std::array<cg::StaggerReadBindings,2>& reads) {
    for(unsigned iteration:{0u,4u}) {
        Machine machine;
        machine.regs[cg::k1::reduction_tail_stagger_iteration.reg.first]=iteration;
        for(const auto& binding:reads) {
            machine.pair(binding.descriptor.reg,0x10000);
            machine.pair(binding.shadow_limit.reg,0x2000);
            machine.pair(binding.wrap.reg,96);
            machine.regs[binding.increment.reg.first]=64;
        }
        machine.run(program);
        for(const auto& binding:reads) {
            assert(machine.pair(binding.descriptor.reg)==(iteration==0?0x10060u:0xff60u));
            assert(machine.pair(binding.shadow_limit.reg)==(iteration==0?0x1fa0u:0x20a0u));
        }
    }
}

void check_remap_transfer(const cg::StoreCoordinates& coordinates,const cg::ReferenceProgram& addresses) {
    cg::ReferenceProgram transfer;
    cg::emit_unmasked_remapped_store(transfer,cg::k1::output_inputs,cg::k1::remap,cg::k1::output,cg::k1::geometry);
    constexpr unsigned stride=73;
    constexpr std::uint64_t base=0x8000;
    std::array<Machine,64> lanes{};
    std::map<unsigned,unsigned> lds;
    const auto& nodes=transfer.instructions.nodes();
    const auto& scatter=std::get<cg::Instruction>(nodes[0]);
    assert(scatter.opcode=="ds_write_b128" && transfer.formats[0].instruction_modifier=="offset:0");
    const auto scatter_address=std::get<cg::Reg>(scatter.operands[0]);
    const auto scatter_values=std::get<cg::Reg>(scatter.operands[1]);
    const auto& write_wait=std::get<cg::Instruction>(nodes[1]);
    assert(write_wait.opcode=="s_waitcnt" && std::get<std::string>(write_wait.operands[0])=="lgkmcnt(0)");
    for(unsigned lane=0;lane<lanes.size();++lane) {
        auto& m=lanes[lane];
        m.vector_regs[27]=lane;
        m.regs[2]=2;
        m.regs[3]=3;
        m.regs[9]=2;
        m.regs[42]=stride;
        m.regs[44]=69;
        m.pair(cg::s(16,2),base+4*48*stride);
        m.run(coordinates.instructions);
        const auto x=4*(lane/16),y=lane%16;
        assert(m.vector_regs[0]==32+x && m.vector_regs[1]==48+y);
        assert(m.vector_regs[2]==69*y && m.vector_regs[3]==stride*y);
        m.run(addresses);
        assert(m.vector_regs[7]==4*(20*y+x));
        const auto row=2*(lane%8),column=lane/8;
        assert(m.vector_regs[4]==32+row && m.vector_regs[5]==48+column && m.vector_regs[6]==column);
        assert(m.vector_regs[8]==4*(20*column+row));
        for(unsigned i=0;i<4;++i)
            m.vector_regs[28+i]=1+x+i+16*y;
        for(unsigned i=0;i<scatter_values.width;++i)
            assert(lds.emplace(m.vector_regs[scatter_address.first]+4*i,m.vector_regs[scatter_values.first+i]).second);
    }
    assert(lds.size()==16*16);

    std::map<std::uint64_t,unsigned> written;
    for(auto& m:lanes) {
        unsigned pending_reads=0;
        for(unsigned i=2;i<nodes.size();++i) {
            const auto& op=std::get<cg::Instruction>(nodes[i]);
            const auto& a=op.operands;
            if(op.opcode=="ds_read_b64") {
                const auto dest=std::get<cg::Reg>(a[0]);
                const auto addr=std::get<cg::Reg>(a[1]);
                const auto offset=std::stoul(transfer.formats[i].instruction_modifier.substr(7));
                for(unsigned word=0;word<dest.width;++word)
                    m.vector_regs[dest.first+word]=lds.at(m.vector_regs[addr.first]+offset+4*word);
                ++pending_reads;
            } else if(op.opcode=="s_waitcnt") {
                assert(pending_reads>0);
                --pending_reads;
                assert(std::get<std::string>(a[0])=="lgkmcnt("+std::to_string(pending_reads)+")");
            } else if(op.opcode=="buffer_store_dwordx2") {
                const auto src=std::get<cg::Reg>(a[0]);
                const auto offset=std::get<cg::Reg>(a[1]);
                const auto descriptor=std::get<cg::Reg>(a[2]);
                for(unsigned word=0;word<src.width;++word)
                    assert(written.emplace(m.pair(descriptor)+m.vector_regs[offset.first]+4*word,
                                           m.vector_regs[src.first+word]).second);
            } else if(op.opcode!="s_nop") {
                cg::ReferenceProgram scalar;
                if(a.size()==2) scalar.emit(op.opcode,{a[0],a[1]});
                else if(a.size()==3) scalar.emit(op.opcode,{a[0],a[1],a[2]});
                else if(a.size()==4) scalar.emit(op.opcode,{a[0],a[1],a[2],a[3]});
                else assert(false);
                m.run(scalar);
            }
        }
        assert(pending_reads==0);
    }
    assert(written.size()==16*16);
    for(unsigned y=0;y<16;++y)
        for(unsigned x=0;x<16;++x)
            assert(written.at(base+4*((48+y)*stride+32+x))==1+x+16*y);
}

std::uint64_t load_second_a(const cg::GroupedSelection& selected,const cg::RoutedArguments& external) {
    Machine cpu;
    cpu.pair(selected.table_base,0x1000);
    cpu.regs[selected.problem_index.first]=1;
    cpu.memory={{0x10d4,0x101},{0x10dc,0x102},{0x10e4,0x103},{0x10ec,0x104},
                {0x10f4,0x105},{0x10fc,0x106},{0x1104,0x107},{0x110c,0x108},
                {0x1114,0x109},{0x111c,0x10a},{0x1124,0x10b},{0x112c,0x10c}};
    cpu.run(external.instructions.instructions,false,"s_load_dword");
    assert(cpu.loads==8);
    return cpu.pair(external.fields.a);
}

void emit_grouped(std::ostream& out,const cg::k0::GroupedRoute& route,const cg::RoutedArguments& external,
                  std::span<const cg::ReferenceAlias> aliases) {
    assert(load_second_a(route.selected,external)==0x103);
    const auto wrong_stride=cg::k0::emit_external_route(route.selected,route.packed_arguments);
    assert(load_second_a(route.selected,wrong_stride)==0x107);
    cg::render_reference_program(out,route.selected.instructions,aliases);
    cg::render_reference_program(out,route.packed_arguments.instructions,aliases);
    cg::render_reference_program(out,external.instructions,aliases);
}

void emit_prefetch(std::ostream& out) {
    const auto program=cg::emit_first_vector_prefetch(cg::k1::vector_tensors,cg::k1::main_inputs.loop_count,
        "label_ShadowInitStart");
    const auto aliases=cg::k1::reduction_aliases();
    cg::render_reference_program(out,program,aliases);
}

void write_pre_main(std::ostream& out,const cg::k1::EntryPreamble& entry,const cg::RoutedArguments& args) {
    auto aliases=entry.aliases;
    for(const auto& read:cg::k1::stagger_inputs.reads)
        for(const auto binding:{read.descriptor,read.shadow_limit,read.wrap,read.increment})
            aliases.push_back({std::string(binding.alias),binding.reg});
    const auto wrap=cg::k1::stagger_inputs.wrap_iteration;
    aliases.push_back({std::string(wrap.alias),wrap.reg});
    cg::k1::write_pre_main(out,args,entry.bindings,aliases);
}

bool write_launch_span(std::ostream& out,std::string_view symbol,std::string_view mode) {
    std::ostringstream preamble;
    const bool whole=mode=="assemble";
    const auto entry=cg::k1::write_entry_preamble(whole?out:preamble,symbol);
    const auto route=cg::k0::emit_grouped_route(entry.bindings,tensilelite::app::k1_configuration.macro_tile,
        cg::k1::external_layout);
    const auto external=cg::k0::emit_external_route(route.selected,route.packed_arguments,cg::k1::external_layout);
    const auto launch=cg::k1::make_launch_setup(entry,route.packed_arguments.fields,external);
    if(whole || mode=="ordinary-launch") cg::k1::write_ordinary_launch_setup(out,launch,entry);
    if(whole || mode=="grouped") emit_grouped(out,route,external,entry.aliases);
    if(whole || mode=="grouped-launch") cg::k1::write_grouped_launch_setup(out,launch,entry,external);
    if(whole || mode=="tile-grid" || mode=="read-addresses") {
        const auto tile=cg::k1::write_tile_grid_setup(mode=="read-addresses"?preamble:out,
            entry,launch.ordinary_grid,external);
        if(whole || mode=="read-addresses") {
            const auto reads=cg::k1::make_read_address_setup(entry.bindings,tile,launch.ordinary_lds,external);
            cg::k1::write_read_address_setup(out,reads,tile);
        }
    }
    if(mode=="pre-main") write_pre_main(out,entry,external);
    if(whole) {
        cg::k1::write_reduction_setup(out);
        emit_prefetch(out);
        write_pre_main(out,entry,external);
        cg::k1::write_main_reduction(out);
        cg::k1::write_optimized_no_load(out);
        cg::k1::write_ordinary_no_load(out);
        out<<"s_endpgm\n";
    }
    return whole || mode=="ordinary-launch" || mode=="grouped" || mode=="grouped-launch" ||
        mode=="tile-grid" || mode=="read-addresses" || mode=="pre-main";
}

void check_vector_schedule() {
    const cg::ReductionTransfers transfers{cg::k1::vector_tensors};
    const auto schedule=cg::emit_reduction_main_schedule(cg::k1::schedule,transfers,cg::k1::main_inputs);
    const auto& nodes=schedule.instructions.nodes();
    for(unsigned access=0;access<3;++access) {
        const auto& wait=std::get<cg::Instruction>(nodes.at(access*3));
        const auto& write=std::get<cg::Instruction>(nodes.at(access*3+1));
        const auto& load=std::get<cg::Instruction>(nodes.at(access*3+2));
        assert(wait.opcode=="s_waitcnt" && std::get<std::string>(wait.operands.at(0))=="vmcnt(2)");
        const auto read_value=std::get<cg::Reg>(write.operands.at(1));
        const auto next_value=std::get<cg::Reg>(load.operands.at(0));
        assert(read_value.first==next_value.first && read_value.width==next_value.width);
        assert(read_value.first==18+2*access && read_value.width==(access==2?4u:2u));
    }
    auto invalid=cg::k1::vector_tensors;
    invalid.front().words_per_access=4;
    try {
        cg::emit_reduction_main_schedule(cg::k1::schedule,{invalid},cg::k1::main_inputs);
        assert(false && "inconsistent staging width accepted");
    } catch(const std::invalid_argument&) {}
}
void write_tail(std::ostream& out,bool assembler_input) {
    const auto registers=cg::k1::reduction_tail_registers({0,4});
    const auto names=cg::k0::reduction_tail_names();
    const auto bindings=cg::k1::reduction_tail_stagger_bindings(registers);
    const auto stagger=cg::k1::emit_tail_stagger_removal(bindings,cg::k1::reduction_tail_stagger_iteration);
    auto aliases=cg::k1::tail_aliases(registers,names,bindings);
    check_masks(registers,names);
    check_stagger(stagger,bindings);
    const cg::k1::TailReloadInputs reload{
        {cg::s(2),"sgprWorkGroup0"},{cg::s(24),"sgprSizeI"},{registers.summation_size,names.summation_size}};
    const auto tail=cg::k1::emit_reduction_tail(registers,names,reload);
    if(assembler_input) {
        out<<".text\n.set UNDEF, 0\n";
        cg::render_reference_aliases(out,aliases);
    }
    cg::render_reduction_tail_transition(out,cg::k1::emit_reduction_tail_preparation(registers,names),aliases);
    cg::render_reference_program(out,cg::k1::emit_reduction_tail_count(registers,names),aliases);
    cg::render_reference_program(out,tail.guard,aliases);
    cg::render_reference_program(out,stagger,aliases);
    cg::render_tail_loads_and_macs(out,tail,aliases);
    if(assembler_input) out<<"s_endpgm\n";
}

void write_output(std::ostream& out,bool assembler_input) {
    const auto coordinates=cg::emit_single_wave_store_coordinates(
        cg::k1::coordinate_inputs,cg::k1::coordinate_regs,cg::k1::geometry,"");
    const auto remap=cg::emit_single_wave_remap(
        cg::k1::coordinate_inputs,cg::k1::remap,cg::k1::log2_bytes,cg::k1::geometry);
    check_remap_transfer(coordinates,remap);
    if(assembler_input) {
        out<<".text\n";
        cg::render_reference_aliases(out,cg::k1::output_aliases());
    }
    cg::k1::write_optimized_output(out);
    if(assembler_input) {
        cg::k1::write_ordinary_output_arguments(out);
        cg::render_reference_program(out,cg::k1::emit_edge_accumulator_shift({0,4}),cg::k1::output_aliases());
        cg::k1::write_ordinary_remap_coordinates(out);
        cg::k1::write_remapped_workspace(out);
        cg::k1::write_ordinary_output_setup(out);
        cg::k1::write_ordinary_full_beta_zero(out);
        cg::k1::write_ordinary_n_edge_beta_zero(out);
        cg::k1::write_ordinary_m_edge_beta_zero(out);
        cg::k1::write_ordinary_output_dispatch(out,true);
        cg::k1::write_ordinary_full_beta_active(out);
        cg::k1::write_ordinary_n_edge_beta_active(out);
        cg::k1::write_ordinary_m_edge_beta_active(out);
        out<<"label_GW_End_2:\n";
        cg::render_reference_program(out,cg::k0::end_kernel_reference(),{});
    }
}

}

int main(int argc,char** argv) {
    if(argc!=3) return 2;
    const std::string_view mode=argv[1],symbol=argv[2];
    if(mode=="entry" || mode=="assemble-entry") {
        const auto entry=cg::k1::write_entry_preamble(std::cout,symbol);
        assert(entry.bindings.kernarg.first==0 && entry.bindings.argument_type.first==5);
        if(mode=="assemble-entry") std::cout<<"label_MultiGemm:\ns_endpgm\n";
    } else if(mode=="tail" || mode=="assemble-tail") write_tail(std::cout,mode=="assemble-tail");
    else if(mode=="optimized-output" || mode=="assemble-output") write_output(std::cout,mode=="assemble-output");
    else if(mode=="ordinary-output-arguments") cg::k1::write_ordinary_output_arguments(std::cout);
    else if(mode=="edge-shift")
        cg::render_reference_program(std::cout,cg::k1::emit_edge_accumulator_shift({0,4}),cg::k1::output_aliases());
    else if(mode=="workspace-output") cg::k1::write_remapped_workspace(std::cout);
    else if(mode=="ordinary-output-setup") cg::k1::write_ordinary_output_setup(std::cout);
    else if(mode=="ordinary-beta-active-dispatch") cg::k1::write_ordinary_output_dispatch(std::cout,true);
    else if(mode=="kernel-end") {
        std::cout<<"label_GW_End_2:\n";
        cg::render_reference_program(std::cout,cg::k0::end_kernel_reference(),{});
    }
    else if(mode=="ordinary-full-beta-zero") cg::k1::write_ordinary_full_beta_zero(std::cout);
    else if(mode=="ordinary-full-beta-active") cg::k1::write_ordinary_full_beta_active(std::cout);
    else if(mode=="ordinary-n-edge-beta-zero") cg::k1::write_ordinary_n_edge_beta_zero(std::cout);
    else if(mode=="ordinary-m-edge-beta-zero") cg::k1::write_ordinary_m_edge_beta_zero(std::cout);
    else if(mode=="ordinary-n-edge-beta-active") cg::k1::write_ordinary_n_edge_beta_active(std::cout);
    else if(mode=="ordinary-m-edge-beta-active") cg::k1::write_ordinary_m_edge_beta_active(std::cout);
    else if(mode=="ordinary-remap") cg::k1::write_ordinary_remap_coordinates(std::cout);
    else if(mode=="reduction-setup") cg::k1::write_reduction_setup(std::cout);
    else if(mode=="prefetch") emit_prefetch(std::cout);
    else if(mode=="optimized-no-load") cg::k1::write_optimized_no_load(std::cout);
    else if(mode=="ordinary-no-load") cg::k1::write_ordinary_no_load(std::cout);
    else if(mode=="main") {
        check_vector_schedule();
        cg::k1::write_main_reduction(std::cout);
    } else if(!write_launch_span(std::cout,symbol,mode)) return 2;
    return std::cout.good()?0:1;
}
