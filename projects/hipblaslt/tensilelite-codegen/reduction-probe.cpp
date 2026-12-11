// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reduction.hpp"
#include "probe.hpp"

#include <iostream>

namespace {
void generate_probe(std::ostream& output) {
    namespace cg=tensilelite::codegen;
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    auto route=cg::k0::emit_grouped_route(entry.bindings);
    const auto grouped=cg::k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=std::move(route.packed_arguments);
    ordinary.route=cg::ArgumentRoute::Ordinary;
    const auto bases=cg::k0::emit_batch_addresses(ordinary,entry.bindings,
        {cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)});
    const auto accumulators=cg::reference_probe_accumulators(cg::ComputeProbeMode::batched);
    auto aliases=cg::k0::batch_read_aliases();
    const auto loop_count=cg::resolve_reference_alias(aliases,"sgprLoopCounterL");
    const cg::k0::ReductionTraversal traversal{
        {loop_count,"sgprLoopCounterL"},{loop_count,"sgprLoopCounterL"},
        {cg::resolve_reference_alias(aliases,"sgprOrigLoopCounter"),"sgprOrigLoopCounter"},
        {ordinary.fields.k,"sgprSizesSum"}};
    const auto reduction=cg::k0::emit_reduction(ordinary,grouped,entry.bindings,bases,traversal,accumulators);
    if(reduction.accumulators.first!=accumulators.first || reduction.accumulators.width!=accumulators.width)
        throw std::logic_error("the reduction changed the shared accumulator assignment");
    const auto marker=[&](std::size_t index,std::string_view boundary) {
        output<<"tl07_span_"<<index<<'_'<<boundary<<":\n";
    };
    output<<".text\n.set UNDEF, 0\n";
    cg::render_reference_aliases(output,aliases);
    const std::array before_tail{
        &reduction.ordinary_lds,&reduction.grouped_lds,&reduction.first_prefetch,&reduction.shadow_init,
        &reduction.main_prep,&reduction.main_schedule,&reduction.optimized_no_load};
    for(std::size_t index=0;index<before_tail.size();++index) {
        marker(index,"begin");
        cg::render_reference_program(output,*before_tail[index],aliases);
        marker(index,"end");
    }
    marker(7,"begin");
    cg::render_reference_program(output,reduction.transition.instructions,aliases);
    cg::render_reference_aliases(output,reduction.transition.staging_aliases);
    output<<'\n';
    marker(7,"end");
    for(const auto& alias:reduction.transition.staging_aliases) {
        const auto existing=std::ranges::find(aliases,alias.name,&cg::ReferenceAlias::name);
        if(existing!=aliases.end()) *existing=alias;
        else aliases.push_back(alias);
    }
    marker(8,"begin");
    cg::render_reference_program(output,reduction.tail.guard,aliases);
    marker(8,"end");
    marker(9,"begin");
    cg::render_tail_loads_and_macs(output,reduction.tail,aliases);
    marker(9,"end");
    output<<"s_endpgm\n";
}
}

int main(int argc,char** argv) {
    if(argc==1) {
        generate_probe(std::cout);
    } else if(argc==2 && std::string_view(argv[1])=="--verify-repeatability") {
        std::ostringstream first,repeat;
        generate_probe(first);
        generate_probe(repeat);
        if(first.view()!=repeat.view()) {
            std::cerr<<"TL-07 assembly changed between generations in the same process\n";
            return 1;
        }
        std::cout<<first.view();
    } else {
        return 2;
    }
    return !std::cout.good();
}
