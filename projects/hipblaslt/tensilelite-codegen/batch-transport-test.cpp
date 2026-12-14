// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "app/k0-external-arguments.hpp"
#include "grouped-scalar-test-model.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using tensilelite::test::instruction_machine;

void memory_pair(instruction_machine& m, unsigned offset, std::uint64_t value) {
    m.memory.at(offset/4)=value;
    m.memory.at(offset/4+1)=value>>32;
}

instruction_machine inputs(const c::routed_arguments& args, const c::batch_address_inputs& in,
    const c::batch_address_registers& r, unsigned batch, unsigned split=1, unsigned k=8,
    std::uint32_t alpha=0x3f800000, std::uint32_t beta=0) {
    const auto& f=args.fields;
    instruction_machine m;
    m.memory.resize(0xa000/4);
    const auto type=static_cast<unsigned>(args.form);
    for (const auto& [reg, value]:std::array{
            std::pair{in.arg_type.range, 0x900u|type}, std::pair{in.gsu.range, split},
            std::pair{in.mapped_x.range, 0u}, std::pair{in.mapped_y.range, 0u},
            std::pair{in.batch_index.range, batch}, std::pair{f.m, 32u}, std::pair{f.n, 32u},
            std::pair{f.batch, 4u}, std::pair{f.k, k}, std::pair{f.alpha, alpha}, std::pair{f.beta, beta}})
        m.write(reg, value);
    m.write(f.a, m.base+0x5000);
    m.write(f.b, m.base+0x6000);
    m.write(f.c, m.base+0x1000);
    m.write(f.d, m.base+0x3000);
    for (const auto stride:{f.stride_a, f.stride_b, f.stride_c, f.stride_d})
        m.write(stride, (std::uint64_t{6}<<32)|6);
    for (const auto& read:r.reads) {
        m.write(read.lane_tile, 3);
        m.write(read.lane_unroll, 2);
    }
    for (const auto& store:r.stores) m.write(store.element_shift.range, 2);
    if (args.pointer_array_offsets) {
        m.write(args.pointer_array_offsets->argument_base.range, m.base+0x9000);
        memory_pair(m, 0x1018, m.base+0x2000);
        memory_pair(m, 0x3018, m.base+0x4000);
        memory_pair(m, 0x5018, m.base+0x7000);
        memory_pair(m, 0x6018, m.base+0x8000);
        memory_pair(m, 0x907c, 0x20);
        memory_pair(m, 0x9084, 0x10);
        memory_pair(m, 0x908c, 0x30);
        memory_pair(m, 0x9094, 0x40);
    }
    return m;
}

c::register_operand low_pair(c::register_name srd) { return c::make_scalar_register_operand(c::register_index{srd.range.first}, c::register_count{2}); }

void run(instruction_machine& m, const c::batch_addresses& result, const c::batch_address_registers& r,
    const c::routed_arguments& arguments, unsigned split_a=0, unsigned split_b=0) {
    const auto& f=arguments.fields;
    const c::kernel_assembly zero_alpha{{c::reference_instructions{
        c::emit_alpha_zero_guard(f.alpha, f.k, "alpha_nonzero", c::wavefront_size::wave64), {}}}};
    const auto execute=[&](std::string_view stage, const c::kernel_assembly& assembly) {
        CAPTURE(stage);
        const auto exit=m.execute(assembly);
        REQUIRE(exit.empty());
    };
    execute("descriptor prepadding", result.prepad);
    execute("zero alpha", zero_alpha);
    execute("A tile", result.a_tile);
    m.write(r.split_offset, split_a);
    execute("A descriptor and B tile", result.a_descriptor_b_tile);
    m.write(r.split_offset, split_b);
    execute("B descriptor", result.b_descriptor_offsets);
    execute("C and D descriptors", result.cd);
}

void pointer_cases(const c::routed_arguments& args, const c::batch_address_inputs& in,
    const c::batch_address_registers& r, const c::batch_addresses& result) {
    const auto pair=[](unsigned offset) { return std::pair{offset, 8u}; };
    const std::vector ab{pair(0x5018), pair(0x908c), pair(0x6018), pair(0x9094)};
    const std::vector cd{pair(0x1018), pair(0x9084), pair(0x3018), pair(0x907c)};
    for (const auto batch:{3u, 0x20000003u}) {
        CAPTURE(batch);
        auto m=inputs(args, in, r, batch);
        run(m, result, r, args);
        auto expected=ab;
        expected.insert(expected.end(), cd.begin(), cd.end());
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
        downstream.emit("s_cmp_eq_u32", {args.fields.beta, 0L});
        downstream.emit("s_cbranch_scc1", {std::string("skip_matrix_c")});
        downstream.emit("s_load_dword", {c::make_scalar_register_operand(c::register_index{76}), low_pair(result.stores[0].descriptor), 0L});
        downstream.emit("s_waitcnt", {std::string("lgkmcnt(0)")});
        downstream.label("skip_matrix_c");
        const c::kernel_assembly later{{c::reference_instructions{std::move(downstream), {}}}};
        const auto zero_beta_exit=m.execute(later);
        REQUIRE(zero_beta_exit.empty());
        REQUIRE(m.loads==expected);
        m.write(args.fields.beta, 0x3f800000);
        const auto active_beta_exit=m.execute(later);
        REQUIRE(active_beta_exit.empty());
        REQUIRE((m.loads.back()==std::pair{0x2010u, 4u}));
    }

    for (const auto& [k, alpha]:std::array{
            std::pair{0u, 0x3f800000u}, std::pair{8u, 0u}, std::pair{8u, 0x80000000u}}) {
        auto m=inputs(args, in, r, 3, 1, k, alpha);
        run(m, result, r, args);
        REQUIRE((m.loads==cd && m.read(args.fields.k)==0));
    }
    auto second_tile=inputs(args, in, r, 3);
    second_tile.write(in.mapped_y.range, 1);
    run(second_tile, result, r, args);
    REQUIRE(second_tile.read(low_pair(result.stores[0].descriptor))==second_tile.base+0x2310);
    REQUIRE(second_tile.read(low_pair(result.stores[1].descriptor))==second_tile.base+0x4320);
    auto multi_split=inputs(args, in, r, 3, 2);
    const auto multi_split_exit=multi_split.execute(result.cd);
    REQUIRE(multi_split_exit.empty());
    REQUIRE(multi_split.loads.empty());
    REQUIRE(multi_split.read(low_pair(result.stores[0].descriptor))==multi_split.base+0x1048);
    REQUIRE(multi_split.read(low_pair(result.stores[1].descriptor))==multi_split.base+0x3048);
}

void strided_case(const c::routed_arguments& args, const c::batch_address_inputs& in,
    const c::batch_address_registers& r) {
    CAPTURE(args.form);
    REQUIRE_FALSE(args.pointer_array_offsets.has_value());
    const auto result=c::emit_batch_addresses(args, in, r);
    auto m=inputs(args, in, r, 3);
    if (args.grouped) {
        // Model a nonzero problem-local workgroup at the route join.
        // Its mapped coordinates are (0,0,3) for this address fixture.
        m.write(args.grouped->local_workgroup, 3);
        REQUIRE(m.read(args.grouped->local_workgroup)==3);
        m.write(in.mapped_x.range, 0);
    }
    m.write(args.fields.c, m.base+0x2000);
    run(m, result, r, args, 8, 4);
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

struct batch_fixture {
    static constexpr c::register_operand scalar(unsigned first, unsigned width=1) {
        return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
    }
    static constexpr c::register_operand vector(unsigned first, unsigned width=1) {
        return c::make_vector_register_operand(c::register_index{first}, c::register_count{width});
    }

    c::batch_address_inputs in{
        {"ArgType", scalar(0)}, {"Split", scalar(1)}, {"X", scalar(2)}, {"Y", scalar(3)}, {"Batch", scalar(4)},
        {"M", "N", "K"}, "K", "SkipPrepad",
        {{{"A", "LeadingA", "BatchA"}, {"B", "LeadingB", "BatchB"},
          {"C", "LeadingC", "BatchC"}, {"D", "LeadingD", "BatchD"}}},
        {{{"ReadStridedA", "ReadDoneA"}, {"ReadStridedB", "ReadDoneB"}}},
        {{{"RouteC", "RegularC", "PointerC", "InitDoneC", "StridedC", "LoadC", "StoreDoneC"},
          {"RouteD", "RegularD", "PointerD", "InitDoneD", "StridedD", "LoadD", "StoreDoneD"}}},
        {{{"UnitA", 1}, {"UnitB", 1}}},
        {"TileY", 32}, {"BufferLimit", 0xffffffff}, {"BufferOOB", 0xfffff000}, {"SrdFlags", 0x20000},
        32, {2, 2}, 1, {8, 8}
    };
    c::routed_arguments args{
        {}, c::argument_form::inline_arguments,
        {scalar(24), scalar(25), scalar(26), scalar(27), scalar(28, 2), scalar(30, 2), scalar(32, 2), scalar(34, 2),
            scalar(36, 2), scalar(38, 2), scalar(40, 2), scalar(42, 2), scalar(44), scalar(45)}, std::nullopt, std::nullopt
    };
    c::batch_address_registers regs{
        scalar(12, 2), scalar(14, 2), scalar(16), vector(28), scalar(64, 2), scalar(66), scalar(67),
        {{{{"SrdA", scalar(48, 4)}, {"LimitA", scalar(56, 2)}, {"OffsetA", vector(0)}, {"ScalarA", scalar(68, 3)}, vector(6), vector(7)},
          {{"SrdB", scalar(52, 4)}, {"LimitB", scalar(58, 2)}, {"OffsetB", vector(2)}, {"ScalarB", scalar(71, 3)}, vector(8), vector(9)}}},
        {c::batch_store_registers{{"SrdC", scalar(16, 4)}, {"ElementShiftC", scalar(8)}},
         c::batch_store_registers{{"SrdD", scalar(20, 4)}, {"ElementShiftD", scalar(9)}}},
        std::nullopt
    };

    void use_deferred_offsets() {
        using enum c::argument_type;
        args.form=c::argument_form::pointer_array;
        args.pointer_array_offsets=c::pointer_array_offset_table{
            {"Arguments", scalar(76, 2)},
            {{"batchOffsetD", u64}, 124}, {{"batchOffsetC", u64}, 132},
            {{"batchOffsetA", u64}, 140}, {{"batchOffsetB", u64}, 148}};
    }

    void use_vector_offsets() {
        in.tile_step={8, 0};
        in.edge_margin={4, 4};
        regs.reads[0].lane_offset.range=vector(0, 2);
        regs.reads[0].vector_coordinates=c::batch_vector_read_coordinates{vector(12, 2), vector(15)};
        regs.reads[1].vector_coordinates=c::batch_vector_read_coordinates{vector(14), vector(16)};
        regs.vector_edge_scratch=vector(17);
    }
};

void execute_batch(instruction_machine& m, const c::batch_addresses& batch, const c::batch_address_registers& regs) {
    REQUIRE(m.execute(batch.prepad).empty());
    REQUIRE(m.execute(batch.a_tile).empty());
    m.write(regs.split_offset, 0);
    REQUIRE(m.execute(batch.a_descriptor_b_tile).empty());
    m.write(regs.split_offset, 0);
    REQUIRE(m.execute(batch.b_descriptor_offsets).empty());
    REQUIRE(m.execute(batch.cd).empty());
}

} // namespace

TEST_CASE("Pointer-array batch arguments load the selected tensor addresses", "[integration][batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto in=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    const auto args=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
    REQUIRE(args.pointer_array_offsets.has_value());
    REQUIRE(args.pointer_array_offsets->c.offset==132);
    const auto result=c::emit_batch_addresses(args, in, regs);
    pointer_cases(args, in, regs, result);
}

TEST_CASE("Strided batch arguments build descriptors for every record form", "[integration][batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto in=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    strided_case(app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::inline_arguments), in, regs);
    const auto grouped_regs=app::resolve_k0_grouped_registers(entry.bindings);
    const auto selection=c::emit_grouped_selection(entry.bindings,
        {app::k0_packed_record.record_bytes(), app::k0_external_record.record_bytes},
        grouped_regs.selection, app::k0_grouped_labels);
    strided_case(c::emit_grouped_arguments(selection, app::k0_packed_record, grouped_regs.packed), in, regs);
    strided_case(c::emit_external_arguments(selection, selection.table_base, app::k0_external_record,
        app::k0_external_registers(grouped_regs.packed.fields)), in, regs);
}

TEST_CASE("Alternate tile geometry uses its own batch scalar offsets", "[integration][batch][arguments]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto args=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
    auto smaller_tile=app::ordinary_gfx950;
    smaller_tile.tile[1]=16;
    smaller_tile.workgroup.x=16;
    smaller_tile.wave_group[1]=1;
    const auto geometry=app::resolve_k0_reduction_geometry(smaller_tile);
    auto alternate_in=app::k0_batch_inputs(entry.bindings);
    alternate_in.macro_tile_y.value=16;
    alternate_in.scalar_offset_steps=geometry.scalar_steps;
    const auto alternate_regs=app::resolve_k0_batch_registers(geometry);
    const auto alternate=c::emit_batch_addresses(args, alternate_in, alternate_regs);
    auto machine=inputs(args, alternate_in, alternate_regs, 3);
    run(machine, alternate, alternate_regs, args);
    for (unsigned tensor=0;tensor<2;++tensor) {
        CAPTURE(tensor);
        const auto offsets=alternate.reads[tensor].scalar_offsets.range;
        REQUIRE((offsets.first==(tensor==0 ? 66u : 73u) && offsets.width==(tensor==0 ? 7u : 3u)));
        for (unsigned i=0;i<offsets.width;++i)
            REQUIRE(machine.read(offsets.part(i))==(tensor==0 ? 48u : 96u)*(i+1));
    }
    auto bad=alternate_regs;
    bad.store_scratch=c::make_scalar_register_operand(c::register_index{72}, c::register_count{2});
    rejects([&] { (void)c::emit_batch_addresses(args, alternate_in, bad); });
}

TEST_CASE("Batch arguments reject invalid offsets and overlapping registers", "[isolated-unit][batch][arguments]") {
    batch_fixture fixture;
    fixture.use_deferred_offsets();
    const auto& [in, args, regs]=fixture;
    auto bad=regs;
    bad.tile_offset=bad.split_offset;
    rejects([&] { (void)c::emit_batch_addresses(args, in, bad); });
    bad=regs;
    bad.store_scratch=args.fields.c;
    rejects([&] { (void)c::emit_batch_addresses(args, in, bad); });
    auto missing=args;
    missing.pointer_array_offsets.reset();
    rejects([&] { (void)c::emit_batch_addresses(missing, in, regs); });
    auto invalid=args;
    invalid.pointer_array_offsets->c.argument.type=c::argument_type::u32;
    rejects([&] { (void)c::emit_batch_addresses(invalid, in, regs); });
}

TEST_CASE("Batch vector offsets clamp each lane against its tile edge", "[isolated-unit][batch][arguments]") {
    batch_fixture fixture;
    fixture.use_vector_offsets();
    const auto& [in, args, regs]=fixture;
    const auto batch=c::emit_batch_addresses(args, in, regs);
    auto m=inputs(args, in, regs, 3);
    SECTION("Interior coordinates keep both vector read positions") {
        execute_batch(m, batch, regs);
        REQUIRE(m.read(batch.reads[0].lane_offset.range.part(0))==42);
        REQUIRE(m.read(batch.reads[0].lane_offset.range.part(1))==138);
        REQUIRE(m.read(batch.reads[1].lane_offset.range)==32);
        REQUIRE(m.read(low_pair(batch.stores[0].descriptor))==m.base+0x1048);
        REQUIRE(m.read(low_pair(batch.stores[1].descriptor))==m.base+0x3048);
        REQUIRE(m.loads.empty());
    }
    SECTION("A partial tile clamps the second A position and the B position") {
        m.write(args.fields.m, 14);
        m.write(args.fields.n, 36);
        m.write(in.mapped_y.range, 1);
        execute_batch(m, batch, regs);
        REQUIRE(m.read(batch.reads[0].lane_offset.range.part(0))==42);
        REQUIRE(m.read(batch.reads[0].lane_offset.range.part(1))==126);
        REQUIRE(m.read(batch.reads[1].lane_offset.range)==26);
    }
    SECTION("A short final tile uses the prepad to clamp before its origin") {
        m.write(args.fields.n, 35);
        m.write(in.mapped_y.range, 1);
        execute_batch(m, batch, regs);
        // The B edge is -1 column. The prepad compensates by one half.
        REQUIRE(m.read(batch.reads[1].lane_offset.range)==24);
    }
}

TEST_CASE("Batch pointer loads apply the selected record's deferred byte offsets",
    "[isolated-unit][batch][arguments]") {
    batch_fixture fixture;
    fixture.use_deferred_offsets();
    const auto& [in, args, regs]=fixture;
    const auto batch=c::emit_batch_addresses(args, in, regs);
    auto m=inputs(args, in, regs, 3);
    memory_pair(m, 0x5018, 0x2fffffff0);
    memory_pair(m, 0x1018, 0x3fffffff0);

    SECTION("Loads from the selected batch and its offset slot preserve pointer carries") {
        execute_batch(m, batch, regs);
        REQUIRE(m.loads==std::vector<std::pair<unsigned, unsigned>>{
            {0x5018, 8}, {0x908c, 8}, {0x6018, 8}, {0x9094, 8},
            {0x1018, 8}, {0x9084, 8}, {0x3018, 8}, {0x907c, 8}});
        REQUIRE(m.read(low_pair(batch.reads[0].descriptor))==0x30000001e);
        REQUIRE(m.read(low_pair(batch.reads[1].descriptor))==m.base+0x803e);
        REQUIRE(m.read(low_pair(batch.stores[0].descriptor))==0x400000000);
        REQUIRE(m.read(low_pair(batch.stores[1].descriptor))==m.base+0x4020);
        REQUIRE(m.read(args.pointer_array_offsets->argument_base.range)==m.base+0x9000);
    }
    SECTION("An empty reduction loads only C and D pointers and their offsets") {
        m.write(args.fields.k, 0);
        execute_batch(m, batch, regs);
        REQUIRE(m.loads==std::vector<std::pair<unsigned, unsigned>>{
            {0x1018, 8}, {0x9084, 8}, {0x3018, 8}, {0x907c, 8}});
        REQUIRE(m.read(low_pair(batch.stores[0].descriptor))==0x400000000);
        REQUIRE(m.read(low_pair(batch.stores[1].descriptor))==m.base+0x4020);
    }
}

TEST_CASE("Batch pointer loads without deferred offsets wait for each selected address", "[isolated-unit][batch][arguments]") {
    batch_fixture fixture;
    auto& [in, args, regs]=fixture;
    in.pointer_array_without_offsets=true; // The joined K1 routes share these instructions.
    args.form=c::argument_form::grouped_packed;
    const auto batch=c::emit_batch_addresses(args, in, regs);
    auto m=inputs(args, in, regs, 3);
    m.write(in.arg_type.range, 3);
    memory_pair(m, 0x5018, m.base+0x7000);
    memory_pair(m, 0x6018, m.base+0x8000);
    memory_pair(m, 0x1018, m.base+0x2000);
    memory_pair(m, 0x3018, m.base+0x4000);

    SECTION("The pointer route reads the four selected slots and no offsets") {
        execute_batch(m, batch, regs);
        REQUIRE(m.loads==std::vector<std::pair<unsigned, unsigned>>{{0x5018, 8}, {0x6018, 8}, {0x1018, 8}, {0x3018, 8}});
        REQUIRE(m.read(low_pair(batch.reads[0].descriptor))==m.base+0x6ffe);
        REQUIRE(m.read(low_pair(batch.reads[1].descriptor))==m.base+0x7ffe);
        REQUIRE(m.read(low_pair(batch.stores[0].descriptor))==m.base+0x2000);
        REQUIRE(m.read(low_pair(batch.stores[1].descriptor))==m.base+0x4000);
    }
    SECTION("Zero reduction leaves the A and B pointer arrays untouched") {
        m.write(args.fields.k, 0);
        execute_batch(m, batch, regs);
        REQUIRE(m.loads==std::vector<std::pair<unsigned, unsigned>>{{0x1018, 8}, {0x3018, 8}});
    }
}

TEST_CASE("Batch descriptors reject unsupported geometry and temporary storage", "[isolated-unit][batch][arguments]") {
    using Catch::Matchers::Message;
    batch_fixture fixture;
    auto& [in, args, regs]=fixture;
    const auto emit=[&] { return c::emit_batch_addresses(args, in, regs); };
    SECTION("Input byte shifts stop at eight bytes per element") {
        in.input_element_shift=3;
        in.prepad_bytes={8, 8};
        REQUIRE_NOTHROW(emit());
        in.input_element_shift=4;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch transport geometry"));
    }
    SECTION("B tile widths must fit the 32 bit instruction operand") {
        in.macro_tile_y.value=std::int64_t{1}<<32;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch transport geometry"));
    }
    SECTION("Scalar offset slots must have a supported width") {
        regs.reads[0].scalar_offsets.range=batch_fixture::scalar(68, 4);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch scalar read offsets"));
    }
    SECTION("An A vector pair needs a nonzero step") {
        fixture.use_vector_offsets();
        in.tile_step[0]=0;
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch vector-read tile step"));
    }
    SECTION("An edge clamp needs temporary vector storage") {
        fixture.use_vector_offsets();
        regs.vector_edge_scratch.reset();
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch read edge needs a scratch VGPR"));
    }
}
