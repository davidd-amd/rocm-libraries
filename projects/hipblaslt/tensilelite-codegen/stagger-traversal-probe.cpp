// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-mapping.hpp"
#include "app/k0-stagger.hpp"
#include "mapped-probe.hpp"
#include "probe.hpp"

namespace {
void generate_probe(std::ostream& out) {
    namespace cg=tensilelite::codegen;
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    const auto route=cg::k0::emit_grouped_route(entry.bindings);
    const auto grouped=cg::k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=route.packed_arguments;
    ordinary.route=cg::ArgumentRoute::Ordinary;
    const auto launch=cg::k0::emit_launch_grid(entry.bindings,route.selected,ordinary.fields);
    const cg::NormalizedTileY normalized_y{launch.ordinary.raw_y};
    const auto tile=cg::k0::map_workgroup(launch.ordinary,normalized_y,entry.bindings);
    const auto bases=cg::k0::emit_batch_addresses(ordinary,entry.bindings,
        {cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)});
    auto aliases=cg::k0::batch_read_aliases();
    const auto bind=[&](std::string_view name) {
        return cg::BatchReadBinding{cg::resolve_reference_alias(aliases,name),name};
    };
    const auto count=bind("sgprLoopCounterL"),original_steps=bind("sgprOrigLoopCounter");
    const cg::k0::ReductionTraversal loop{
        count,count,original_steps,{ordinary.fields.k,"sgprSizesSum"}};
    const auto stagger=cg::k0::emit_stagger_traversal(tile,bases,loop,original_steps);
    const auto reduction=cg::k0::emit_reduction(ordinary,grouped,entry.bindings,bases,stagger.reduction,
        cg::reference_probe_accumulators(cg::ComputeProbeMode::batched));
    const auto render=[&](const cg::ReferenceProgram& program) {
        cg::render_reference_program(out,program,aliases);
    };
    const auto span=[&](unsigned index,const cg::ReferenceProgram& program) {
        out<<"tl08b_span_"<<index<<"_begin:\n";
        render(program);
        out<<"tl08b_span_"<<index<<"_end:\n";
    };

    out<<".text\n.set UNDEF, 0\n";
    cg::render_reference_aliases(out,aliases);

    // WGM maps the fixture input (1, 0) to (0, 1) with a factor of two.
    cg::ReferenceProgram fixture;
    const auto set=[&](cg::Reg reg,std::int64_t value) { fixture.emit("s_mov_b32",{reg,value}); };
    set(launch.ordinary.raw_x,1);
    set(normalized_y.reg,0);
    set(cg::k0::tile_counts[0],3);
    set(cg::k0::tile_counts[1],5);
    set(entry.bindings.wgm,2);
    render(fixture);
    render(tile.instructions);

    // The fixture supplies TL-09's split-local count and byte increments.
    fixture={};
    set(loop.full_steps.reg,8);
    set(original_steps.reg,8);
    set(cg::k0::entry_registers.stagger,0x2108);
    set(bind("sgprGlobalReadIncsA").reg,64);
    set(bind("sgprGlobalReadIncsB").reg,128);
    render(fixture);
    span(0,stagger.initialization);

    out<<"tl08b_prefetch_begin:\n";
    render(reduction.first_prefetch);
    span(1,stagger.first_prefetch_advance);
    cg::render_reference_banner(out,"End setupNewTile");
    render(reduction.shadow_init);
    out<<"tl08b_prefetch_end:\n";

    render(reduction.main_prep);
    span(2,stagger.first_scheduled_advance);
    render(reduction.main_schedule);
    span(3,stagger.second_scheduled_advance);
    render(reduction.optimized_no_load);
    cg::render_reduction_tail_transition(out,reduction.transition,aliases);

    fixture={};
    set(loop.tail_steps.reg,5);
    render(fixture);
    out<<"tl08b_tail_begin:\n";
    render(reduction.tail.guard);
    span(4,stagger.tail_removal);
    cg::render_tail_loads_and_macs(out,reduction.tail,aliases);
    out<<"tl08b_tail_end:\ns_endpgm\n";
}
}

int main(int argc,char** argv) {
    return tensilelite::codegen::run_mapped_probe(argc,argv,generate_probe);
}
