// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "app/k0-external-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using tensilelite::test::instruction_machine;

void memory_pair(instruction_machine& m,unsigned offset,std::uint64_t value) {
    m.memory.at(offset/4)=value;
    m.memory.at(offset/4+1)=value>>32;
}

instruction_machine inputs(const c::routed_arguments& args,const c::batch_address_inputs& in,
    const c::batch_address_registers& r,unsigned batch,unsigned split=1,unsigned k=8,
    std::uint32_t alpha=0x3f800000,std::uint32_t beta=0) {
    const auto& f=args.fields;
    instruction_machine m;
    m.memory.resize(0xa000/4);
    const auto type=static_cast<unsigned>(args.form);
    for (const auto& [reg,value]:std::array{
            std::pair{in.arg_type.range,0x900u|type},std::pair{in.gsu.range,split},
            std::pair{in.mapped_x.range,0u},std::pair{in.mapped_y.range,0u},
            std::pair{in.batch_index.range,batch},std::pair{f.m,32u},std::pair{f.n,32u},
            std::pair{f.batch,4u},std::pair{f.k,k},std::pair{f.alpha,alpha},std::pair{f.beta,beta}})
        m.write(reg,value);
    m.write(f.a,m.base+0x5000);
    m.write(f.b,m.base+0x6000);
    m.write(f.c,m.base+0x1000);
    m.write(f.d,m.base+0x3000);
    for (const auto stride:{f.stride_a,f.stride_b,f.stride_c,f.stride_d})
        m.write(stride,(std::uint64_t{6}<<32)|6);
    for (const auto& read:r.reads) {
        m.write(read.lane_tile,3);
        m.write(read.lane_unroll,2);
    }
    for (const auto& store:r.stores) m.write(store.element_shift.range,2);
    if (args.pointer_array_offsets) {
        m.write(args.pointer_array_offsets->argument_base.range,m.base+0x9000);
        memory_pair(m,0x1018,m.base+0x2000);
        memory_pair(m,0x3018,m.base+0x4000);
        memory_pair(m,0x5018,m.base+0x7000);
        memory_pair(m,0x6018,m.base+0x8000);
        memory_pair(m,0x907c,0x20);
        memory_pair(m,0x9084,0x10);
        memory_pair(m,0x908c,0x30);
        memory_pair(m,0x9094,0x40);
    }
    return m;
}

c::register_operand low_pair(c::register_name srd) { return c::make_scalar_register_operand(c::register_index{srd.range.first},c::register_count{2}); }

void run(instruction_machine& m,const c::batch_addresses& result,const c::batch_address_registers& r,
    const c::routed_arguments& arguments,unsigned split_a=0,unsigned split_b=0) {
    const auto& f=arguments.fields;
    const c::kernel_assembly zero_alpha{{c::reference_instructions{
        c::emit_alpha_zero_guard(f.alpha,f.k,"alpha_nonzero",c::wavefront_size::wave64),{}}}};
    const auto execute=[&](std::string_view stage,const c::kernel_assembly& assembly) {
        CAPTURE(stage);
        const auto exit=m.execute(assembly);
        REQUIRE(exit.empty());
    };
    execute("descriptor prepadding",result.prepad);
    execute("zero alpha",zero_alpha);
    execute("A tile",result.a_tile);
    m.write(r.split_offset,split_a);
    execute("A descriptor and B tile",result.a_descriptor_b_tile);
    m.write(r.split_offset,split_b);
    execute("B descriptor",result.b_descriptor_offsets);
    execute("C and D descriptors",result.cd);
}

void pointer_cases(const c::routed_arguments& args,const c::batch_address_inputs& in,
    const c::batch_address_registers& r,const c::batch_addresses& result) {
    const auto pair=[](unsigned offset) { return std::pair{offset,8u}; };
    const std::vector ab{pair(0x5018),pair(0x908c),pair(0x6018),pair(0x9094)};
    const std::vector cd{pair(0x1018),pair(0x9084),pair(0x3018),pair(0x907c)};
    for (const auto batch:{3u,0x20000003u}) {
        CAPTURE(batch);
        auto m=inputs(args,in,r,batch);
        run(m,result,r,args);
        auto expected=ab;
        expected.insert(expected.end(),cd.begin(),cd.end());
        REQUIRE(m.loads==expected);
        REQUIRE(m.read(low_pair(result.reads[0].descriptor))==m.base+0x702e);
        REQUIRE(m.read(low_pair(result.reads[1].descriptor))==m.base+0x803e);
        REQUIRE(m.read(low_pair(result.stores[0].descriptor))==m.base+0x2010);
        REQUIRE(m.read(low_pair(result.stores[1].descriptor))==m.base+0x4020);
        REQUIRE(m.read(args.fields.beta)==0); // C slot was read before the beta-controlled epilogue.
        REQUIRE(m.read(result.batch_index)==batch);
        REQUIRE(m.read(result.reads[0].lane_offset.range)==42);
        REQUIRE(m.read(result.reads[1].lane_offset.range)==32);
        for (const auto& read:result.reads)
            for (unsigned lane=0;lane<3;++lane)
                REQUIRE(m.read(read.scalar_offsets.range.part(lane))==96*(lane+1));

        // A downstream mock reads a C element only when beta is active.
        // Its product counterpart belongs to the output ticket.
        c::instruction_sequence downstream;
        downstream.emit("s_cmp_eq_u32",{args.fields.beta,0L});
        downstream.emit("s_cbranch_scc1",{std::string("skip_matrix_c")});
        downstream.emit("s_load_dword",{c::make_scalar_register_operand(c::register_index{76}),low_pair(result.stores[0].descriptor),0L});
        downstream.emit("s_waitcnt",{std::string("lgkmcnt(0)")});
        downstream.label("skip_matrix_c");
        const c::kernel_assembly later{{c::reference_instructions{std::move(downstream),{}}}};
        const auto zero_beta_exit=m.execute(later);
        REQUIRE(zero_beta_exit.empty());
        REQUIRE(m.loads==expected);
        m.write(args.fields.beta,0x3f800000);
        const auto active_beta_exit=m.execute(later);
        REQUIRE(active_beta_exit.empty());
        REQUIRE((m.loads.back()==std::pair{0x2010u,4u}));
    }

    for (const auto& [k,alpha]:std::array{
            std::pair{0u,0x3f800000u},std::pair{8u,0u},std::pair{8u,0x80000000u}}) {
        auto m=inputs(args,in,r,3,1,k,alpha);
        run(m,result,r,args);
        REQUIRE((m.loads==cd && m.read(args.fields.k)==0));
    }
    auto second_tile=inputs(args,in,r,3);
    second_tile.write(in.mapped_y.range,1);
    run(second_tile,result,r,args);
    REQUIRE(second_tile.read(low_pair(result.stores[0].descriptor))==second_tile.base+0x2310);
    REQUIRE(second_tile.read(low_pair(result.stores[1].descriptor))==second_tile.base+0x4320);
    auto multi_split=inputs(args,in,r,3,2);
    const auto multi_split_exit=multi_split.execute(result.cd);
    REQUIRE(multi_split_exit.empty());
    REQUIRE(multi_split.loads.empty());
    REQUIRE(multi_split.read(low_pair(result.stores[0].descriptor))==multi_split.base+0x1048);
    REQUIRE(multi_split.read(low_pair(result.stores[1].descriptor))==multi_split.base+0x3048);
}

void strided_case(const c::routed_arguments& args,const c::batch_address_inputs& in,
    const c::batch_address_registers& r) {
    CAPTURE(args.form);
    REQUIRE_FALSE(args.pointer_array_offsets.has_value());
    const auto result=c::emit_batch_addresses(args,in,r);
    auto m=inputs(args,in,r,3);
    if (args.grouped) {
        // Model a nonzero problem-local workgroup at the route join.
        // Its mapped coordinates are (0,0,3) for this address fixture.
        m.write(args.grouped->local_workgroup,3);
        REQUIRE(m.read(args.grouped->local_workgroup)==3);
        m.write(in.mapped_x.range,0);
    }
    m.write(args.fields.c,m.base+0x2000);
    run(m,result,r,args,8,4);
    REQUIRE(m.loads.empty());
    REQUIRE(m.read(low_pair(result.stores[0].descriptor))==m.base+0x2048);
    REQUIRE(m.read(low_pair(result.stores[1].descriptor))==m.base+0x3048);
    REQUIRE(m.read(low_pair(result.reads[0].descriptor))==m.base+0x5032);
    REQUIRE(m.read(low_pair(result.reads[1].descriptor))==m.base+0x6052);
    REQUIRE(m.read(result.argument_addresses[0])==m.base+0x4ffe);
    REQUIRE(m.read(result.batch_index)==3);
}

template<class call_type> void rejects(call_type call) {
    REQUIRE_THROWS_AS(call(), std::invalid_argument);
}

} // namespace

TEST_CASE("Pointer-array batch arguments load the selected tensor addresses", "[batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto in=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    const auto args=app::k0_ordinary_routed_arguments(entry.bindings,c::argument_form::pointer_array);
    REQUIRE(args.pointer_array_offsets.has_value());
    REQUIRE(args.pointer_array_offsets->c.offset==132);
    const auto result=c::emit_batch_addresses(args,in,regs);
    pointer_cases(args,in,regs,result);
}

TEST_CASE("Strided batch arguments build descriptors for every record form", "[batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto in=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    strided_case(app::k0_ordinary_routed_arguments(entry.bindings,c::argument_form::inline_arguments),in,regs);
    const auto grouped_regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto selection=c::emit_grouped_selection(entry.bindings,
        {app::k0_packed_record.record_bytes(),app::k0_external_record.record_bytes},
        grouped_regs.selection,app::k0_grouped_labels);
    strided_case(c::emit_grouped_arguments(selection,app::k0_packed_record,grouped_regs.packed),in,regs);
    strided_case(c::emit_external_arguments(selection,selection.table_base,app::k0_external_record,
        app::k0_external_registers(grouped_regs.packed.fields)),in,regs);
}

TEST_CASE("Alternate tile geometry uses its own batch scalar offsets", "[batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto args=app::k0_ordinary_routed_arguments(entry.bindings,c::argument_form::pointer_array);
    auto smaller_tile=app::ordinary_gfx950;
    smaller_tile.tile[1]=16;
    smaller_tile.workgroup.x=16;
    smaller_tile.wave_group[1]=1;
    const auto geometry=app::resolve_k0_reduction_geometry(smaller_tile);
    auto alternate_in=app::k0_batch_inputs(entry.bindings);
    alternate_in.macro_tile_y.value=16;
    alternate_in.scalar_offset_steps=geometry.scalar_steps;
    const auto alternate_regs=app::resolve_k0_batch_registers(geometry);
    const auto alternate=c::emit_batch_addresses(args,alternate_in,alternate_regs);
    auto machine=inputs(args,alternate_in,alternate_regs,3);
    run(machine,alternate,alternate_regs,args);
    for (unsigned tensor=0;tensor<2;++tensor) {
        CAPTURE(tensor);
        const auto offsets=alternate.reads[tensor].scalar_offsets.range;
        REQUIRE((offsets.first==(tensor==0 ? 66u : 73u) && offsets.width==(tensor==0 ? 7u : 3u)));
        for (unsigned i=0;i<offsets.width;++i)
            REQUIRE(machine.read(offsets.part(i))==(tensor==0 ? 48u : 96u)*(i+1));
    }
    auto bad=alternate_regs;
    bad.store_scratch=c::make_scalar_register_operand(c::register_index{72},c::register_count{2});
    rejects([&] { (void)c::emit_batch_addresses(args,alternate_in,bad); });
}

TEST_CASE("Batch arguments reject invalid offsets and overlapping registers", "[batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto in=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    const auto args=app::k0_ordinary_routed_arguments(entry.bindings,c::argument_form::pointer_array);
    auto bad=regs;
    bad.tile_offset=bad.split_offset;
    rejects([&] { (void)c::emit_batch_addresses(args,in,bad); });
    bad=regs;
    bad.store_scratch=args.fields.c;
    rejects([&] { (void)c::emit_batch_addresses(args,in,bad); });
    auto missing=args;
    missing.pointer_array_offsets.reset();
    rejects([&] { (void)c::emit_batch_addresses(missing,in,regs); });
    auto invalid=args;
    invalid.pointer_array_offsets->c.argument.type=c::argument_type::u32;
    rejects([&] { (void)c::emit_batch_addresses(invalid,in,regs); });
}
