// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"
#include "gsu-probe-body.hpp"

#include "app/k0-entry-composition.hpp"
#include "app/k0-output.hpp"
#include "app/ordinary-launch.hpp"
#include "app/ordinary-pre-main.hpp"
#include "app/ordinary-reduction.hpp"

#include <sstream>

namespace tensilelite::codegen {

namespace {
enum class OutputStage { workspace, setup, beta_zero, beta_active, complete };

struct SplitCountSite {
    std::streamoff body_start=-1, region_start=-1;
    SplitCountRequest request{};
    std::vector<ReferenceAlias> aliases;
};

KernelDescriptor write_ordinary(std::ostream& out,OutputStage stage,
                                const kernel::configuration& config=app::k0_configuration,
                                std::string_view symbol=k0::kernel_symbol,SplitCountSite* count_site=nullptr) {
    const bool complete=stage==OutputStage::complete;
    const bool direct_output=stage!=OutputStage::workspace;
    const auto bindings=ordinary::launch_bindings(config);
    auto launch=ordinary::emit_launch(config,bindings);
    const auto& entry=launch.entry;
    const auto& route=launch.route;
    const auto& grouped=launch.grouped;
    const auto& args=launch.ordinary;
    const auto& fields=args.fields;
    auto& aliases=launch.aliases;
    const auto pre_main=ordinary::emit_pre_main(launch.grid.ordinary,entry.bindings,args,aliases,config,
                                                bindings,count_site!=nullptr);
    const auto& [split,bases,stagger,descriptors,workspace]=pre_main;
    const auto metadata=ordinary::reference_declarations(symbol,config,bindings);
    const AccumulatorRange accumulators{0,metadata.kernel.registers.accumulator_count};
    const auto reduction=ordinary::emit_reduction(fields,entry.bindings,bases,stagger.reduction,
        accumulators,config,bindings);
    const auto serial=bindings.entry.serial;

    const auto render=[&](const ReferenceProgram& program) {
        render_reference_program(out,program,aliases);
    };
    const auto mark=[&](std::string_view labels) {
        if(!complete) out<<labels;
    };
    const auto span=[&](std::string_view owner,unsigned index,const ReferenceProgram& program) {
        if(complete) {
            render(program);
        } else {
            const auto marker=std::string(owner)+"_span_"+std::to_string(index);
            out<<marker<<"_begin:\n";
            render(program);
            out<<marker<<"_end:\n";
        }
    };

    if(complete) {
        ordinary::write_launch_preamble(out,config,launch,metadata,count_site?&count_site->body_start:nullptr);
    } else {
        out<<".text\n.set UNDEF, 0\n";
        render_reference_aliases(out,aliases);
    }
    span("tl08a",0,launch.grid.xcc.instructions);
    render(entry.ordinary_dispatch);
    render(launch.ordinary_lds);
    span("tl08a",1,launch.grid.ordinary.instructions);
    render(route.selected.instructions);
    render(route.packed_arguments.instructions);
    render(grouped.instructions);
    render(launch.grouped_lds);
    render(entry.grouped_early_stop);
    span("tl08a",2,launch.grid.grouped.instructions);
    render(grouped.join);
    if(complete) render_reference_aliases(out,launch.tile_aliases);
    span("tl05",0,bases.programs[0]);
    render(k0::alpha_guard_reference(fields.alpha,fields.k,"label_AlphaNonZero",WavefrontSize::wave64));
    if(complete) k0::write_tile_setup_begin(out);

    mark("tl09_setup_begin:\n");
    span("tl09",0,split.coordinates.instructions);
    span("tl08a",3,split.tile.instructions);
    span("tl05",1,bases.programs[1]);
    span("tl09",1,split.read_offsets[0]);
    span("tl05",2,bases.programs[2]);
    span("tl09",2,split.read_offsets[1]);
    span("tl05",3,bases.programs[3]);
    span("tl09",3,split.increments);
    if(count_site) {
        count_site->region_start=out.tellp();
        count_site->request=split.count_request;
        count_site->aliases=aliases;
    } else {
        span("tl09",4,split.counts.full_count);
    }
    span("tl08b",0,stagger.initialization);
    mark("tl09_setup_end:\n");

    mark("tl08b_prefetch_begin:\n");
    render(reduction.first_prefetch);
    span("tl08b",1,stagger.first_prefetch_advance);
    render_reference_banner(out,"End setupNewTile");
    render(reduction.shadow_init);
    mark("tl08b_prefetch_end:\ntl10_address_begin:\n");
    span("tl05",4,bases.programs[4]);
    span("tl10",0,workspace.instructions);
    mark("tl10_address_end:\n");

    render(reduction.main_prep);
    span("tl08b",2,stagger.first_scheduled_advance);
    render(reduction.main_schedule);
    span("tl08b",3,stagger.second_scheduled_advance);
    if(direct_output) mark("tl07a_optimized_begin:\n");
    render(reduction.optimized_no_load);
    if(direct_output) {
        const auto optimized=k0::emit_output_setup(accumulators,descriptors,split.tile,
            fields,entry.bindings,OutputSetupRoute::OptimizedNoLoad,config,serial);
        const auto epilogue_aliases=output_epilogue_aliases(optimized.epilogue);
        aliases.insert(aliases.end(),epilogue_aliases.begin(),epilogue_aliases.end());
        mark("tl07a_span_0_begin:\n");
        render(optimized.arguments);
        render(optimized.store.instructions);
        render(optimized.scale_and_bias);
        render(k0::emit_optimized_output(optimized,split.tile,fields,config.macro_tile));
        mark("tl07a_span_0_end:\n");
    }
    render_reduction_tail_transition(out,reduction.transition,aliases);
    if(direct_output) mark("tl07a_optimized_end:\ntl07a_ordinary_begin:\n");

    mark("tl09_tail_begin:\n");
    span("tl09",5,split.counts.tail_count);
    mark("tl08b_tail_begin:\n");
    render(reduction.tail.guard);
    span("tl08b",4,stagger.tail_removal);
    render_tail_loads_and_macs(out,reduction.tail,aliases);
    mark("tl08b_tail_end:\ntl09_tail_end:\n");
    const auto render_ordinary_setup=[&](const OutputSetup& setup) {
        mark("tl07a_span_1_begin:\n");
        render(setup.arguments);
        render(setup.store.instructions);
        mark("tl07a_span_1_end:\n");
        span("tl10",1,k0::emit_workspace_stores(split,fields,workspace,setup.accumulators,setup.store,config.macro_tile));
        span("tl07a",2,setup.scale_and_bias);
        mark("tl07a_ordinary_end:\n");
    };
    if(complete || stage==OutputStage::beta_active) {
        const auto output=k0::emit_output(accumulators,descriptors,split.tile,fields,
                                          entry.bindings,config,serial);
        render_ordinary_setup(output.setup);
        span("tl07b",0,output.ordinary.beta_zero);
        span("tl07c",0,output.ordinary.beta_active);
    } else if(direct_output) {
        const auto setup=k0::emit_output_setup(accumulators,descriptors,split.tile,
            fields,entry.bindings,OutputSetupRoute::Ordinary,config,serial);
        render_ordinary_setup(setup);
        if(stage==OutputStage::beta_zero) {
            span("tl07b",0,k0::emit_beta_zero_output(setup,split.tile,fields,config.macro_tile));
            // The beta-active branch and shared output join are supplied by TL-07c.
            out<<k0::beta_active_label<<":\ns_endpgm\n"<<k0::ordinary_output_end<<":\n";
        }
    } else {
        const auto output=k0::emit_workspace_output(split,fields,workspace,accumulators,config.macro_tile);
        out<<"tl10_store_begin:\n";
        render(output.coordinates.instructions);
        span("tl10",1,output.stores);
        out<<"tl10_store_end:\n";
    }
    render(k0::end_kernel_reference());
    if(stage==OutputStage::beta_active) out<<"tl07c_exit_end:\n";
    return metadata.kernel;
}
}

void write_gsu_probe(std::ostream& out) {
    write_ordinary(out,OutputStage::workspace);
}

void write_output_setup_probe(std::ostream& out) {
    write_ordinary(out,OutputStage::setup);
}

void write_beta_zero_output_probe(std::ostream& out) {
    write_ordinary(out,OutputStage::beta_zero);
}

void write_beta_active_output_probe(std::ostream& out) {
    write_ordinary(out,OutputStage::beta_active);
}

KernelDescriptor write_ordinary_kernel(std::ostream& out,const kernel::configuration& config,
                                       std::string& symbol,decltype(&lower_llvm_split_count) lower_split_count) {
    symbol=ordinary::kernel_symbol(config);
    if(!lower_split_count) return write_ordinary(out,OutputStage::complete,config,symbol);

    // The retained body has a hole for the operations the LLVM kernel function will generate.
    std::ostringstream retained;
    retained.exceptions(std::ios::failbit|std::ios::badbit);
    SplitCountSite site;
    const auto descriptor=write_ordinary(retained,OutputStage::complete,config,symbol,&site);
    const auto text=std::move(retained).str();
    if(site.body_start<0 || site.region_start<=site.body_start ||
       static_cast<std::size_t>(site.region_start)>=text.size())
        throw std::logic_error("missing ordinary split-count composition site");

    const auto body_start=static_cast<std::size_t>(site.body_start);
    const auto region_start=static_cast<std::size_t>(site.region_start);
    const auto source=std::string_view(text);
    const auto divide=emit_full_split_division(site.request);
    std::ostringstream divider;
    render_reference_program(divider,divide,site.aliases);
    const auto divider_text=std::move(divider).str();
    const auto& [bindings,inputs,scratch]=site.request;
    const auto lowered=lower_split_count({symbol,source.substr(body_start,region_start-body_start),
        divider_text,source.substr(region_start),inputs.depth_u,inputs.encoding.count_mask,
        bindings.effective_k.reg.first,bindings.packed_gsu.reg.first,bindings.loop_count.reg.first,
        bindings.original_loop_count.reg.first,bindings.split_index_remainder.reg.first,
        bindings.split_index_remainder.reg.part(1).first,scratch.full_scalar.first,
        scratch.full_quotient.first,scratch.full_remainder.first});
    std::array<std::string_view,8> opcodes;
    std::ranges::copy(lowered.opcodes,opcodes.begin());
    const auto region=emit_full_split_count(site.request,divide,opcodes);
    out<<source.substr(0,region_start);
    render_reference_program(out,region,site.aliases);
    out<<source.substr(region_start);
    return descriptor;
}

}
