// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "grouped-scalar-test-model.hpp"
#include "gsu-partition.hpp"
#include "workspace-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using tensilelite::test::instruction_machine;
using tensilelite::test::workspace_exit;
using tensilelite::test::workspace_machine;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;

void put_pointer(instruction_machine& m, unsigned relative, std::uint64_t value) {
    m.memory.at(relative/4)=value;
    m.memory.at(relative/4+1)=value>>32;
}

std::vector<const c::assembly_instruction*> instructions(const c::kernel_assembly& code) {
    std::vector<const c::assembly_instruction*> result;
    for (const auto& section:code.sections)
        if (const auto* body=std::get_if<c::reference_instructions>(&section))
            for (const auto& node:body->sequence.nodes())
                if (const auto* inst=std::get_if<c::assembly_instruction>(&node))
                    result.push_back(inst);
    return result;
}

bool waits_after_pointer_loads(const c::kernel_assembly& code) {
    const auto ops=instructions(code);
    unsigned checked=0;
    for (std::size_t i=0;i<ops.size();++i) {
        if (ops[i]->opcode!="s_load_dwordx2") continue;
        if (i+1==ops.size() || ops[i+1]->opcode!="s_waitcnt"
            || std::get<std::string>(ops[i+1]->operands.at(0))!="lgkmcnt(0)") return false;
        ++checked;
    }
    return checked==4;
}

bool mutate_first_load_or_wait(c::kernel_assembly& code, bool remove_wait) {
    const auto op=remove_wait ? "s_waitcnt" : "s_load_dwordx2";
    for (auto& section:code.sections) {
        auto* body=std::get_if<c::reference_instructions>(&section);
        if (!body) continue;
        c::instruction_sequence replacement;
        bool changed=false;
        for (const auto& node:body->sequence.nodes()) {
            if (const auto* label=std::get_if<c::assembly_label>(&node)) {
                replacement.label(label->name);
                continue;
            }
            const auto& inst=std::get<c::assembly_instruction>(node);
            const auto& args=inst.operands;
            if (!changed && inst.opcode==op) {
                changed=true;
                if (!remove_wait) // Fold the C matrix offset into the array slot load.
                    replacement.emit(op, {args.at(0), args.at(1), std::int64_t{16}});
                continue;
            }
            switch (args.size()) {
            case 1: replacement.emit(inst.opcode, {args[0]}); break;
            case 2: replacement.emit(inst.opcode, {args[0], args[1]}); break;
            case 3: replacement.emit(inst.opcode, {args[0], args[1], args[2]}); break;
            default: FAIL("unexpected node type");
            }
        }
        if (!changed) continue;
        *body=c::reference_instructions{std::move(replacement), {}};
        return true;
    }
    return false;
}

TEST_CASE("Batch transport loads the selected pointers and waits for scalar reads", "[integration]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    const auto inputs=app::k0_batch_inputs(entry.bindings);
    const auto regs=app::resolve_k0_batch_registers();
    const auto inline_args=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::inline_arguments);
    const auto array_args=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
    REQUIRE(array_args.pointer_array_offsets->c.offset==0x84);
    const auto strided=c::emit_batch_addresses(inline_args, inputs, regs);
    const auto pointer=c::emit_batch_addresses(array_args, inputs, regs);
    const auto c_base=make_scalar_register_operand(register_index{regs.stores[0].descriptor.range.first}, register_count{2});
    const auto d_base=make_scalar_register_operand(register_index{regs.stores[1].descriptor.range.first}, register_count{2});

    const auto state=[&](unsigned type, unsigned batch, std::uint64_t c_offset, unsigned count=1u) {
        instruction_machine m;
        m.memory.resize(0x6000/4);
        m.write(inputs.arg_type.range, 0xab000000u|type);
        m.write(inputs.gsu.range, 0x2220c000u|count);
        m.write(inputs.mapped_y.range, 0);
        m.write(inputs.batch_index.range, batch);
        m.write(inline_args.fields.c, m.base+c_offset);
        m.write(inline_args.fields.d, m.base+0x3000);
        m.write(inline_args.fields.stride_c, (std::uint64_t(6)<<32)|64);
        m.write(inline_args.fields.stride_d, (std::uint64_t(6)<<32)|64);
        for (const auto store:regs.stores) m.write(store.element_shift.range, 2);
        m.write(array_args.pointer_array_offsets->argument_base.range, m.base+0x5000);
        put_pointer(m, 0x5000+0x84, 16);
        put_pointer(m, 0x5000+0x7c, 32);
        return m;
    };

    auto inline_run=state(0, 3, 0x2000);
    REQUIRE((inline_run.execute(strided.cd).empty() && inline_run.loads.empty()));
    REQUIRE(inline_run.read(c_base)==instruction_machine::base+0x2048);

    REQUIRE(waits_after_pointer_loads(pointer.cd));
    auto removed_wait=pointer.cd;
    REQUIRE(mutate_first_load_or_wait(removed_wait, true));
    REQUIRE(!waits_after_pointer_loads(removed_wait));

    for (const unsigned batch:{3u, 0x20000000u, 0x20000003u}) {
        const unsigned low_slot=batch==0x20000000u ? 0 : 24;
        auto m=state(3, batch, 0x1000);
        put_pointer(m, 0x1000+low_slot, m.base+0x2000);
        put_pointer(m, 0x3000+low_slot, m.base+0x4000);
        put_pointer(m, 0x1000+low_slot+16, m.base+0x6000); // Decoy at the wrong slot.
        const std::vector<std::pair<unsigned, unsigned>> reads{
            {0x1000+low_slot, 8}, {0x5084, 8}, {0x3000+low_slot, 8}, {0x507c, 8}};
        auto mutated=m;
        REQUIRE((m.execute(pointer.cd).empty() && m.loads==reads));
        REQUIRE((m.read(c_base)==m.base+0x2010 && m.read(d_base)==m.base+0x4020));
        if (batch==3) {
            auto wrong_slot=pointer.cd;
            REQUIRE(mutate_first_load_or_wait(wrong_slot, false));
            REQUIRE((mutated.execute(wrong_slot).empty() && mutated.loads!=reads));
            REQUIRE((mutated.loads.front().first==0x1028 && mutated.read(c_base)==m.base+0x6010));
        }
    }

    // base=0x1fffffff8, so index 3 adds 24 with a carry into the high SGPR.
    auto carry=state(3, 3, 0);
    put_pointer(carry, 0x18, carry.base+0x2000);
    put_pointer(carry, 0x3018, carry.base+0x4000);
    REQUIRE(carry.execute(pointer.cd).empty());
    REQUIRE((carry.loads.front().first==0x18 && carry.read(c_base)==carry.base+0x2010));

    auto split_bypass=state(3, 3, 0x2000, 2);
    REQUIRE((split_bypass.execute(pointer.cd).empty() && split_bypass.loads.empty()));
    REQUIRE(split_bypass.read(c_base)==instruction_machine::base+0x2048); // Synthetic ArgType 3 with split two.
}

constexpr c::register_name x{"X", make_scalar_register_operand(register_index{2})}, y{"Y", make_scalar_register_operand(register_index{3})}, z{"Batch", make_scalar_register_operand(register_index{4})}, gsu{"GSU", make_scalar_register_operand(register_index{46})}, tiles_y{"TilesY", make_scalar_register_operand(register_index{15})};
constexpr c::split_coordinate_inputs coord_args{tiles_y, {gsu, c::split_argument_encoding::version3, false},
    {"one_split", "tile_round_robin", "rr_end", "coordinates_done"}};
constexpr c::split_coordinate_registers coord_regs{y, {"SplitIndex", make_scalar_register_operand(register_index{6}, register_count{2})},
    {{{"CShift", make_scalar_register_operand(register_index{8})}, {"DShift", make_scalar_register_operand(register_index{9})}}}, make_scalar_register_operand(register_index{16}), make_vector_register_operand(register_index{12}, register_count{2})};

constexpr c::workspace_layout layout{{"C", make_scalar_register_operand(register_index{20}, register_count{4})}, {"D", make_scalar_register_operand(register_index{16}, register_count{4})}, {"Free", make_scalar_register_operand(register_index{24}, register_count{3})},
    {"CStrideN", make_scalar_register_operand(register_index{44})}, {"CStrideB", make_scalar_register_operand(register_index{45})}, 4, "direct_address", {"retire_bpe", "retire_c"}};
constexpr c::workspace_store_inputs inputs{{"M", make_scalar_register_operand(register_index{24})}, {"N", make_scalar_register_operand(register_index{25})}, {"TilesM", make_scalar_register_operand(register_index{14})}, tiles_y,
    layout.stride_c_n, {"DStrideN", make_scalar_register_operand(register_index{42})}, {"OOB", 0xfffff000},
    {"direct_output", "partial", "partial_factor", "normal", "normal_end", "edge_m", "edge_n", "partial_end", "kernel_end"},
    {"retire_scale", "retire_scale_srd"}};
constexpr c::workspace_store_registers store_regs{{make_vector_register_operand(register_index{30}), make_vector_register_operand(register_index{31}), make_vector_register_operand(register_index{32}), make_vector_register_operand(register_index{33})}, make_scalar_register_operand(register_index{8}), make_scalar_register_operand(register_index{12}),
    make_scalar_register_operand(register_index{28}, register_count{2}), make_scalar_register_operand(register_index{58}, register_count{2}), make_scalar_register_operand(register_index{62}, register_count{2}), make_scalar_register_operand(register_index{30}), make_vector_register_operand(register_index{37}), make_vector_register_operand(register_index{39}, register_count{2}), make_vector_register_operand(register_index{36}), make_vector_register_operand(register_index{39}, register_count{2}), make_vector_register_operand(register_index{37}, register_count{2}), {"Values", make_vector_register_operand(register_index{30}, register_count{11})}};
constexpr c::accumulator_range acc{8, 4};

TEST_CASE("Batch and split coordinates select distinct workspace ranges", "[integration]") {
    const auto split=c::emit_split_coordinates({{}, x, y, z}, coord_args, coord_regs);
    const c::workspace_partition_info bindings{split.argument.packed, split.index_pair, split.raw_x, split.normalized_y.binding, split.batch};
    const auto slice=c::emit_workspace_address(bindings, layout, {make_scalar_register_operand(register_index{72}, register_count{2}), make_scalar_register_operand(register_index{74}, register_count{2})});
    const auto stores=c::emit_workspace_store(slice, acc, inputs, store_regs);
    const auto coordinate=[&](unsigned count, unsigned flags, unsigned raw_y, unsigned logical_y) {
        workspace_machine m;
        m.write(gsu.range, 0x22200000u|flags|count);
        m.write(y.range, raw_y);
        m.write(z.range, 1);
        m.write(tiles_y.range, logical_y);
        m.write(split.index_pair.range, 0xdeadbeef000000ffull);
        REQUIRE(m.run(split.instructions, acc)==workspace_exit::fallthrough);
        REQUIRE((m.read(z.range)==1 && m.read(coord_regs.element_shifts[0].range)==2));
        return m;
    };

    for (const auto& [flags, want_y, want_index]:std::array{
            std::array{0u, 0u, 1u}, std::array{0x4000u, 1u, 0u}, std::array{0x8000u, 0u, 1u}}) {
        auto m=coordinate(2, flags, 1, 3);
        REQUIRE((m.read(split.normalized_y.binding.range)==want_y && m.read(split.index_pair.range.part(0))==want_index));
    }
    REQUIRE(coordinate(1, 0, 0, 1).read(split.index_pair.range)==0);
    const auto mock0=c::checked_workspace_tile({0, 1024, 256}, 1, 0, 0, 128);
    const auto mock1=c::checked_workspace_tile({0, 1024, 256}, 1, 1, 0, 128);
    REQUIRE((mock0.begin==1024 && mock0.end==1152 && mock1.begin==1280 && mock1.end==1408 && !mock0.overlaps(mock1)));

    // TL-10's CPU host record yields the following D base for batch 1.
    const auto active_run=[&](unsigned count, unsigned raw_y, bool alias_split0) {
        auto m=coordinate(count, 0, raw_y, 1);
        m.write(make_scalar_register_operand(register_index{16}, register_count{2}), 0x502000);
        m.write(make_scalar_register_operand(register_index{18}), 0xfffff000);
        m.write(make_scalar_register_operand(register_index{19}), 0x20000);
        m.write(make_scalar_register_operand(register_index{20}, register_count{2}), 0x805000);
        for (const auto& [r, value]:std::array{
                std::pair{make_scalar_register_operand(register_index{24}), 64u}, std::pair{make_scalar_register_operand(register_index{25}), 32u}, std::pair{make_scalar_register_operand(register_index{26}), 2u}, std::pair{make_scalar_register_operand(register_index{14}), 2u},
                std::pair{make_scalar_register_operand(register_index{44}), 64u}, std::pair{make_scalar_register_operand(register_index{45}), 2048u}, std::pair{make_scalar_register_operand(register_index{42}), 64u}})
            m.write(r, value);
        if (alias_split0) m.write(split.index_pair.range.part(0), 0);
        REQUIRE((m.run(slice.instructions, acc)==workspace_exit::fallthrough && m.read(make_scalar_register_operand(register_index{20}, register_count{2}))==0x805000));
        const auto d=m.read(make_scalar_register_operand(register_index{16}, register_count{2}));
        const auto target=m.run(stores, acc, inputs.labels.split_one, inputs.labels.kernel_end);
        REQUIRE(target==(count==1 ? workspace_exit::final_epilogue : workspace_exit::kernel_end));
        if (count==1) REQUIRE((d==0x502000 && m.stores.empty()));
        return m;
    };

    const auto direct=active_run(1, 0, false);
    const auto p0=active_run(2, 0, false), p1=active_run(2, 1, false), aliased=active_run(2, 1, true);
    const auto a=c::checked_workspace_tile({0x500000, 8192, 16384}, 1, 0, 0, 8192);
    const auto b=c::checked_workspace_tile({0x500000, 8192, 16384}, 1, 1, 0, 8192);
    REQUIRE((a.begin==0x502000 && a.end==0x504000 && b.begin==0x506000 && b.end==0x508000 && !a.overlaps(b)));
    REQUIRE((direct.stores.empty() && p0.clipped==0 && p1.clipped==0 && p0.stores.size()==4 && p1.stores.size()==4));
    for (unsigned i=0;i<4;++i) {
        REQUIRE((p0.stores[i].first==0x502000+i*256 && p1.stores[i].first==0x506000+i*256));
        REQUIRE((p0.stores[i].second==p0.accumulators[i] && p1.stores[i].second==p1.accumulators[i]));
        REQUIRE((p0.stores[i].first+4<=a.end && p1.stores[i].first+4<=b.end));
    }
    REQUIRE((aliased.stores==p0.stores && aliased.stores.front().first<b.begin));
}

} // namespace
