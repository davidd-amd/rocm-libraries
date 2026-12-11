// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-mapping.hpp"
#include "app/k0-reduction-lds.hpp"
#include "mapped-probe.hpp"

namespace {
void generate_probe(std::ostream& out) {
    namespace cg=tensilelite::codegen;
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    const auto route=cg::k0::emit_grouped_route(entry.bindings);
    const auto& fields=route.packed_arguments.fields;
    const auto external=cg::k0::emit_external_route(route.selected,route.packed_arguments);
    const auto launch=cg::k0::emit_launch_grid(entry.bindings,route.selected,fields);
    const cg::NormalizedTileY normalized_y{entry.bindings.workgroups.part(1)};
    const auto tile=cg::k0::map_workgroup(launch.grouped,normalized_y,entry.bindings);
    const auto aliases=cg::k0::entry_aliases();
    const auto render=[&](const cg::ReferenceProgram& program) {
        cg::render_reference_program(out,program,aliases);
    };
    const auto span=[&](unsigned index,const cg::ReferenceProgram& program) {
        out<<"tl08a_span_"<<index<<"_begin:\n";
        render(program);
        out<<"tl08a_span_"<<index<<"_end:\n";
    };

    out<<".text\n";
    cg::render_reference_aliases(out,aliases);
    span(0,launch.xcc.instructions);
    render(entry.ordinary_dispatch);
    render(cg::k0::emit_lds_setup(fields,false).instructions);
    span(1,launch.ordinary.instructions);
    render(route.selected.instructions);
    render(route.packed_arguments.instructions);
    render(external.instructions);
    render(cg::k0::emit_lds_setup(external.fields,true).instructions);
    render(entry.grouped_early_stop);
    span(2,launch.grouped.instructions);
    render(external.join);

    // Supply the normalized Y register that TL-09 will produce at this join.
    cg::ReferenceProgram split_fixture;
    split_fixture.emit("s_mov_b32",{normalized_y.reg,std::int64_t{1}});
    render(split_fixture);
    span(3,tile.instructions);
    out<<"s_endpgm\n";
}
}

int main(int argc,char** argv) {
    return tensilelite::codegen::run_mapped_probe(argc,argv,generate_probe);
}
