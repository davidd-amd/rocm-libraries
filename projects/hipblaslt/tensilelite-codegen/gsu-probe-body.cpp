// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "gsu-probe-body.hpp"

#include "app/k0-gsu.hpp"
#include "app/k0-workspace.hpp"
#include "probe.hpp"

namespace tensilelite::codegen {

void write_gsu_probe(std::ostream& out) {
    const auto entry=emit_kernel_entry(k0::entry_inputs(),k0::entry_registers);
    const auto route=k0::emit_grouped_route(entry.bindings);
    const auto grouped=k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=route.packed_arguments;
    ordinary.route=ArgumentRoute::Ordinary;
    const auto launch=k0::emit_launch_grid(entry.bindings,route.selected,ordinary.fields);
    constexpr BatchReadScratch read_scratch{s(16,2),s(18,2),s(20),v(12)};
    const auto split=k0::emit_split_partition(launch.ordinary,entry.bindings,ordinary.fields,read_scratch);
    const auto bases=k0::emit_batch_addresses(ordinary,entry.bindings,read_scratch,
        k0::OutputTileAddress{split.tile.y,split.tile.batch});
    const auto stagger=k0::emit_stagger_traversal(split.tile,bases,split.traversal,split.traversal.consumed_tail_steps);
    const auto reduction=k0::emit_reduction(ordinary,grouped,entry.bindings,bases,stagger.reduction,
        reference_probe_accumulators(ComputeProbeMode::batched));
    const auto workspace=k0::emit_workspace_address(split,ordinary.fields,{{},bases.descriptors[2],bases.descriptors[3]});
    const auto output=k0::emit_workspace_output(split,ordinary.fields,workspace,reduction.accumulators);

    auto aliases=k0::batch_read_aliases();
    const auto render=[&](const ReferenceProgram& program) {
        render_reference_program(out,program,aliases);
    };
    const auto span=[&](std::string_view owner,unsigned index,const ReferenceProgram& program) {
        const auto marker=std::string(owner)+"_span_"+std::to_string(index);
        out<<marker<<"_begin:\n";
        render(program);
        out<<marker<<"_end:\n";
    };

    out<<".text\n.set UNDEF, 0\n";
    render_reference_aliases(out,aliases);
    span("tl08a",0,launch.xcc.instructions);
    render(entry.ordinary_dispatch);
    render(reduction.ordinary_lds);
    span("tl08a",1,launch.ordinary.instructions);
    render(route.selected.instructions);
    render(route.packed_arguments.instructions);
    render(grouped.instructions);
    render(reduction.grouped_lds);
    render(entry.grouped_early_stop);
    span("tl08a",2,launch.grouped.instructions);
    render(grouped.join);
    span("tl05",0,bases.programs[0]);
    render(k0::alpha_guard_reference(ordinary.fields.alpha,ordinary.fields.k,"label_AlphaNonZero",WavefrontSize::wave64));

    out<<"tl09_setup_begin:\n";
    span("tl09",0,split.coordinates.instructions);
    span("tl08a",3,split.tile.instructions);
    span("tl05",1,bases.programs[1]);
    span("tl09",1,split.read_offsets[0]);
    span("tl05",2,bases.programs[2]);
    span("tl09",2,split.read_offsets[1]);
    span("tl05",3,bases.programs[3]);
    span("tl09",3,split.increments);
    span("tl09",4,split.counts.full_count);
    span("tl08b",0,stagger.initialization);
    out<<"tl09_setup_end:\n";

    out<<"tl08b_prefetch_begin:\n";
    render(reduction.first_prefetch);
    span("tl08b",1,stagger.first_prefetch_advance);
    render_reference_banner(out,"End setupNewTile");
    render(reduction.shadow_init);
    out<<"tl08b_prefetch_end:\n";
    out<<"tl10_address_begin:\n";
    span("tl05",4,bases.programs[4]);
    span("tl10",0,workspace.instructions);
    out<<"tl10_address_end:\n";

    render(reduction.main_prep);
    span("tl08b",2,stagger.first_scheduled_advance);
    render(reduction.main_schedule);
    span("tl08b",3,stagger.second_scheduled_advance);
    render(reduction.optimized_no_load);
    render_reduction_tail_transition(out,reduction.transition,aliases);

    out<<"tl09_tail_begin:\n";
    span("tl09",5,split.counts.tail_count);
    out<<"tl08b_tail_begin:\n";
    render(reduction.tail.guard);
    span("tl08b",4,stagger.tail_removal);
    render_tail_loads_and_macs(out,reduction.tail,aliases);
    out<<"tl08b_tail_end:\ntl09_tail_end:\ntl10_store_begin:\n";
    render(output.coordinates.instructions);
    span("tl10",1,output.stores);
    out<<"tl10_store_end:\n";
    render(k0::end_kernel_reference());
}

}
