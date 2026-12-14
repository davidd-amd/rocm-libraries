// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-composition.hpp"
#include "grouped-scalar-test-model.hpp"
#include "workspace-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <map>

namespace {
namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
using tensilelite::test::instruction_machine;
using tensilelite::test::workspace_exit;
using tensilelite::test::workspace_machine;
using c::make_scalar_register_operand;
using c::register_index;
using c::register_count;
using c::make_vector_register_operand;
using pair=std::pair<unsigned, unsigned>;

void copy_node(c::instruction_sequence& target, const c::node& node) {
    if (const auto* label=std::get_if<c::assembly_label>(&node)) { target.label(label->name); return; }
    const auto& op=std::get<c::assembly_instruction>(node);
    const auto& a=op.operands;
    switch (a.size()) {
    case 1: target.emit(op.opcode, {a[0]}); break;
    case 2: target.emit(op.opcode, {a[0], a[1]}); break;
    case 3: target.emit(op.opcode, {a[0], a[1], a[2]}); break;
    case 4: target.emit(op.opcode, {a[0], a[1], a[2], a[3]}); break;
    default: FAIL("unexpected node type");
    }
}

c::kernel_assembly dereference_before_zero_guard(c::kernel_assembly code) {
    for (auto& section:code.sections) {
        auto* body=std::get_if<c::reference_instructions>(&section);
        if (!body) continue;
        const auto& nodes=body->sequence.nodes();
        for (unsigned i=0;i<body->styles.size();++i) {
            if (body->styles[i].comment!="Don't dereference Pointer array if SizesSum == 0") continue;
            constexpr std::array order{"s_cmp_eq_u32", "s_cbranch_scc1", "s_add_u32", "s_addc_u32", "s_load_dwordx2", "s_waitcnt"};
            for (unsigned j=0;j<order.size();++j)
                REQUIRE(std::get<c::assembly_instruction>(nodes.at(i+j)).opcode==order[j]);
            c::instruction_sequence mutant;
            for (unsigned j=0;j<i;++j) copy_node(mutant, nodes[j]);
            // Move slot address, pointer load and its wait before the guard.
            for (unsigned j=i+2;j<i+6;++j) copy_node(mutant, nodes[j]);
            copy_node(mutant, nodes[i]);
            copy_node(mutant, nodes[i+1]);
            for (unsigned j=i+6;j<nodes.size();++j) copy_node(mutant, nodes[j]);
            *body=c::reference_instructions{std::move(mutant), {}};
            return code;
        }
    }
    throw std::runtime_error("pointer array zero-K guard not emitted");
}

void guarded_pointer_routes(const c::kernel_entry_bindings& entry) {
    const auto args=app::k0_ordinary_routed_arguments(entry, c::argument_form::pointer_array);
    const auto inputs=app::k0_batch_inputs(entry);
    const auto regs=app::resolve_k0_batch_registers();
    const auto batch=c::emit_batch_addresses(args, inputs, regs);
    const auto& f=args.fields;
    const c::kernel_assembly alpha_guard{{c::reference_instructions{
        c::emit_alpha_zero_guard(f.alpha, f.k, "label_AlphaNonZero", c::wavefront_size::wave64), {}}}};
    const auto a_bad=dereference_before_zero_guard(batch.a_descriptor_b_tile);
    const auto b_bad=dereference_before_zero_guard(batch.b_descriptor_offsets);

    const auto prepare=[&](unsigned k, unsigned alpha) {
        instruction_machine m;
        m.memory.resize(0xa000/4);
        for (const auto& [r, n]:std::array{
                std::pair{f.m, 32u}, std::pair{f.n, 32u}, std::pair{f.batch, 4u}, std::pair{f.k, k},
                std::pair{f.alpha, alpha}, std::pair{f.beta, 0u}, std::pair{inputs.arg_type.range, 0xab000003u},
                std::pair{inputs.gsu.range, 1u}, std::pair{inputs.mapped_x.range, 0u},
                std::pair{inputs.mapped_y.range, 0u}, std::pair{inputs.batch_index.range, 3u}}) m.write(r, n);
        m.write(f.a, m.base+0x1000); m.write(f.b, m.base+0x3000);
        m.write(f.c, m.base+0x5000); m.write(f.d, m.base+0x7000);
        for (const auto form:{f.stride_a, f.stride_b, f.stride_c, f.stride_d})
            m.write(form, (std::uint64_t(2048)<<32)|32);
        for (const auto& read:regs.reads) { m.write(read.lane_tile, 0); m.write(read.lane_unroll, 0); }
        for (const auto store:regs.stores) m.write(store.element_shift.range, 2);
        m.write(args.pointer_array_offsets->argument_base.range, m.base+0x9000);
        const auto pair=[&](unsigned place, std::uint64_t n) {
            m.memory.at(place/4)=n; m.memory.at(place/4+1)=n>>32;
        };
        pair(0x1018, m.base+0x2000); pair(0x3018, m.base+0x4000);
        pair(0x5018, m.base+0x6000); pair(0x7018, m.base+0x8000);
        pair(0x907c, 0x20); pair(0x9084, 0x10); pair(0x908c, 0x30); pair(0x9094, 0x40);
        REQUIRE((m.execute(batch.prepad).empty() && m.execute(alpha_guard).empty()));
        REQUIRE((m.execute(batch.a_tile).empty() && m.loads.empty()));
        return m;
    };

    const auto check=[&](unsigned k, unsigned alpha, unsigned effective, const c::kernel_assembly& a,
                         const c::kernel_assembly& b, const std::vector<pair>& a_events,
                         const std::vector<pair>& b_events) {
        auto m=prepare(k, alpha);
        REQUIRE(m.read(f.k)==effective);
        m.write(regs.split_offset, 0);
        REQUIRE((m.execute(a).empty() && m.loads==a_events));
        m.loads.clear(); m.write(regs.split_offset, 0);
        REQUIRE((m.execute(b).empty() && m.loads==b_events));
        m.loads.clear();
        REQUIRE(m.execute(batch.cd).empty());
        REQUIRE((m.loads==std::vector<pair>{{0x5018, 8}, {0x9084, 8}, {0x7018, 8}, {0x907c, 8}}));
        REQUIRE(m.read(make_scalar_register_operand(register_index{batch.stores[0].descriptor.range.first}, register_count{2}))==m.base+0x6010);
        REQUIRE(m.read(make_scalar_register_operand(register_index{batch.stores[1].descriptor.range.first}, register_count{2}))==m.base+0x8020);
    };

    check(0, 0x3f800000, 0, batch.a_descriptor_b_tile, batch.b_descriptor_offsets, {}, {});
    check(160, 0, 0, batch.a_descriptor_b_tile, batch.b_descriptor_offsets, {}, {});
    check(160, 0x3f800000, 160, batch.a_descriptor_b_tile, batch.b_descriptor_offsets,
          {{0x1018, 8}, {0x908c, 8}}, {{0x3018, 8}, {0x9094, 8}});
    // The two mutations each cause a forbidden load despite effective K=0.
    check(0, 0x3f800000, 0, a_bad, batch.b_descriptor_offsets, {{0x1018, 8}}, {});
    check(0, 0x3f800000, 0, batch.a_descriptor_b_tile, b_bad, {}, {{0x3018, 8}});
}

constexpr std::uint64_t workspace_base=0x500000, output_base=0x400000;
constexpr unsigned rows=33, columns=32, batches=2, batch=1;

// CPU model of the preserved PostGSU2_VW1 conversion's strided branch:
// linear index guard, packed workspace coordinates and split spacing,
// and one D word per valid work item. The remaining workspace lanes use
// zero in this model; the two emitted partials at row 32 are required.
std::map<std::uint64_t, float> convert(
    const std::map<std::uint64_t, std::uint32_t>& raw, unsigned logical_rows) {
    std::map<std::uint64_t, float> output;
    constexpr unsigned lda_w=33, batch_w=1056, lda_d=41, batch_d=1312;
    const unsigned split_w=1+(logical_rows-1)+(columns-1)*lda_w+(batches-1)*batch_w;
    for (unsigned id=0;id<2304;++id) { // Pinned host emits nine groups of 256.
        if (id>=logical_rows*columns*batches) continue;
        const unsigned m=id%logical_rows, n=(id/logical_rows)%columns, z=id/(logical_rows*columns);
        const auto w0=workspace_base+4*(m+n*lda_w+z*batch_w);
        const auto d=output_base+4*(m+n*lda_d+z*batch_d);
        float sum=0;
        for (const auto address:{w0, w0+4*split_w})
            if (const auto partial=raw.find(address);partial!=raw.end()) sum+=std::bit_cast<float>(partial->second);
        // Host supplies alpha=2, beta=0.5, ReLU and scale/bias pointers.
        // Use synthetic contents for these pointers: scale=2, C=6, bias=-1.
        output.emplace(d, std::max(0.0f, sum*2.0f*2.0f+0.5f*6.0f-1.0f));
    }
    return output;
}

void uneven_split_edge(const c::kernel_entry_bindings& entry) {
    const auto route=app::k0_ordinary_routed_arguments(entry, c::argument_form::inline_arguments);
    const auto& f=route.fields;
    const auto batch_regs=app::resolve_k0_batch_registers();
    const auto batch_in=app::k0_batch_inputs(entry);
    constexpr c::accumulator_range accumulators{0, 4};
    constexpr c::register_name free{"sgprSizesFree", make_scalar_register_operand(register_index{24}, register_count{3})}, tiles_x{"sgprNumWorkGroups0", make_scalar_register_operand(register_index{14})}, tiles_y{"sgprNumWorkGroups1", make_scalar_register_operand(register_index{15})};
    const c::raw_grid raw{{}, batch_in.mapped_x, batch_in.mapped_y, batch_in.batch_index};
    const auto traversal=app::emit_k0_split_traversal(entry, route, raw, tiles_x, tiles_y, batch_regs, accumulators);
    const auto& p=traversal.partition;
    const auto ordinary=app::emit_k0_output_setup(entry, route, traversal, batch_in).ordinary;
    const auto workspace=app::emit_k0_workspace(traversal, route, batch_in, tiles_x, tiles_y, free, ordinary.lanes);
    REQUIRE((workspace.slice.partition.index_pair.range.first==p.coordinates.index_pair.range.first
           && ordinary.accumulators.first==traversal.reduction.accumulators.first));

    const std::array<std::vector<unsigned>, 2> expected_steps{{{0, 2, 4}, {1, 3}}};
    const std::array<std::uint64_t, 2> expected_base{0x501080, 0x503180};
    const auto run=[&](unsigned index, unsigned serial, bool permit_oob) {
        workspace_machine m;
        for (const auto& [r, n]:std::array{
                std::pair{raw.x.range, 1u}, std::pair{raw.y.range, index}, std::pair{raw.batch.range, batch},
                std::pair{entry.gsu.range, 2u}, std::pair{entry.arg_type.range, 0u}, std::pair{entry.wgm.range, 1u},
                std::pair{entry.stagger.range, 0u}, std::pair{entry.serial.range, serial},
                std::pair{tiles_x.range, 2u}, std::pair{tiles_y.range, 1u}, std::pair{f.k, 160u},
                std::pair{f.m, rows}, std::pair{f.n, columns}, std::pair{f.batch, batches},
                std::pair{f.stride_b.part(0), 32u}, std::pair{f.stride_c.part(0), 33u},
                std::pair{f.stride_d.part(0), 33u}, std::pair{f.stride_c.part(1), 1056u},
                std::pair{f.stride_d.part(1), 1056u}}) m.write(r, n);
        const auto exec=[&](const c::kernel_assembly& part) { REQUIRE(m.run(part, accumulators)==workspace_exit::fallthrough); };
        exec(p.coordinates.instructions); exec(p.mapped.instructions);
        REQUIRE((m.read(p.coordinates.index_pair.range.part(0))==index && m.read(p.mapped.y.range)==0
               && m.read(p.mapped.x.range)==1 && m.read(p.mapped.batch.range)==batch));
        exec(p.loop.start_offsets[0]); exec(p.loop.start_offsets[1]);
        const auto start=m.read(p.loop.start_offset_elements);
        exec(p.loop.read_increments); exec(p.loop.full_count);
        const auto inc=m.read(p.loop.increments[0].range);
        const auto count=m.read(p.loop.count.original.range);
        REQUIRE((inc==128 && count==expected_steps[index].size()));
        std::vector<unsigned> steps;
        for (unsigned i=0;i<count;++i) steps.push_back(start/32+i*inc/64);
        REQUIRE(steps==expected_steps[index]);

        // Seed read SRDs after the already checked start offsets. The disabled
        // stagger initialization must preserve these pointer bases.
        for (const auto& read:traversal.addresses.reads) {
            m.write(make_scalar_register_operand(register_index{read.descriptor.range.first}, register_count{2}), 0x123000);
            m.write(read.shadow_limit.range, 0x100000);
        }
        exec(p.stagger.initialize);
        REQUIRE(m.read(p.stagger.wrap_target.range)==2);
        for (const auto& read:traversal.addresses.reads)
            REQUIRE(m.read(make_scalar_register_operand(register_index{read.descriptor.range.first}, register_count{2}))==0x123000);

        // Follow the emitted strided C/D fragment with the same split and tile
        // bindings. The separate scalar model represents its pending loads.
        instruction_machine addresses;
        for (const auto r:{batch_in.gsu.range, batch_in.mapped_y.range, batch_in.batch_index.range,
                f.stride_c, f.stride_d, batch_regs.stores[0].element_shift.range, batch_regs.stores[1].element_shift.range})
            addresses.write(r, m.read(r));
        addresses.write(f.c, workspace_base); addresses.write(f.d, workspace_base);
        REQUIRE((addresses.execute(traversal.addresses.cd).empty() && addresses.loads.empty()));
        for (const auto& store:traversal.addresses.stores)
            for (unsigned i=0;i<4;++i) {
                const auto r=store.descriptor.range.part(i);
                m.write(r, addresses.read(r));
            }
        REQUIRE(m.read(make_scalar_register_operand(register_index{16}, register_count{2}))==0x501080);
        exec(workspace.slice.instructions);
        REQUIRE(m.read(make_scalar_register_operand(register_index{16}, register_count{2}))==expected_base[index]);

        exec(p.loop.tail);
        REQUIRE(m.read(p.loop.count.remaining.range)==0);
        exec(ordinary.instructions);
        REQUIRE((m.read(ordinary.lanes.m)==32+serial && m.read(ordinary.lanes.n)==0));
        if (permit_oob) m.write(f.m, 34); // Mutate only the workspace M predicate, not the split layout.
        const auto value=std::bit_cast<std::uint32_t>(index ? 5.0f : 3.0f);
        m.accumulators.fill(value);
        REQUIRE(m.run(workspace.stores, accumulators, "label_GSU_5", "label_KernelEnd")==workspace_exit::kernel_end);
        return m;
    };

    std::map<std::uint64_t, std::uint32_t> partials;
    for (unsigned index=0;index<2;++index) {
        const auto valid=run(index, 0, false), invalid=run(index, 1, false), unmasked=run(index, 1, true);
        REQUIRE((valid.stores.size()==4 && valid.clipped==0 && invalid.stores.empty() && invalid.clipped==4));
        REQUIRE((unmasked.stores.size()==4 && unmasked.stores.front().first==expected_base[index]+132));
        for (unsigned j=0;j<4;++j) {
            REQUIRE(valid.stores[j].first==expected_base[index]+128+132*j);
            REQUIRE(partials.emplace(valid.stores[j]).second);
        }
    }
    const auto a=c::checked_workspace_tile({workspace_base, 4224, 8448}, batch, 0, 0, 4224);
    const auto b=c::checked_workspace_tile({workspace_base, 4224, 8448}, batch, 1, 0, 4224);
    REQUIRE((a.begin==0x501080 && a.end==0x502100 && b.begin==0x503180 && b.end==0x504200 && !a.overlaps(b)));
    const auto final=convert(partials, 33);
    const auto wrong=convert(partials, 34);
    REQUIRE((final.size()==2112 && final.at(0x401500)==34.0f && !final.contains(0x401504)));
    REQUIRE(wrong.contains(0x401504)); // A final row-extent mutation admits the first invalid row.
}

} // namespace

TEST_CASE("Pointer array loads respect the effective K zero guard", "[integration]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    guarded_pointer_routes(entry.bindings);
}

TEST_CASE("Uneven splits traverse K independently and clip partial and final output", "[integration]") {
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    uneven_split_edge(entry.bindings);
}
