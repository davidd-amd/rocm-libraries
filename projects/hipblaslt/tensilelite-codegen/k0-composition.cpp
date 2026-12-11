// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation.hpp"
#include "gsu-probe-body.hpp"

#include "app/k0-entry-composition.hpp"
#include "app/k0-gsu.hpp"
#include "app/k0-output.hpp"
#include "app/k0-preamble.hpp"
#include "probe.hpp"

namespace tensilelite::codegen {

namespace {
enum class OutputStage { workspace, setup, beta_zero, beta_active, complete };

void write_k0(std::ostream& out,OutputStage stage,const kernel::configuration& config=app::k0_configuration) {
    const bool complete=stage==OutputStage::complete;
    const bool direct_output=stage!=OutputStage::workspace;
    const auto entry=emit_kernel_entry(k0::entry_inputs(config.launch_layout),k0::entry_registers);
    const auto route=k0::emit_grouped_route(entry.bindings,config.macro_tile);
    const auto grouped=k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=route.packed_arguments;
    ordinary.route=ArgumentRoute::Ordinary;
    const auto launch=k0::emit_launch_grid(entry.bindings,route.selected,ordinary.fields);
    constexpr BatchReadScratch read_scratch{s(16,2),s(18,2),s(20),v(12)};
    const auto split=k0::emit_split_partition(launch.ordinary,entry.bindings,ordinary.fields,read_scratch,config.depth_u);
    const auto bases=k0::emit_batch_addresses(ordinary,entry.bindings,read_scratch,
        k0::OutputTileAddress{split.tile.y,split.tile.batch},config);
    const auto stagger=k0::emit_stagger_traversal(split.tile,bases,split.traversal,split.traversal.consumed_tail_steps);
    const auto reduction=k0::emit_reduction(ordinary,grouped,entry.bindings,bases,stagger.reduction,
        reference_probe_accumulators(ComputeProbeMode::batched),config);
    const OutputBatchAddresses descriptors{{},bases.descriptors[2],bases.descriptors[3]};
    const auto workspace=k0::emit_workspace_address(split,ordinary.fields,descriptors);

    auto aliases=k0::batch_read_aliases();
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
        k0::write_preamble(out,k0::kernel_symbol,entry,aliases,config);
    } else {
        out<<".text\n.set UNDEF, 0\n";
        render_reference_aliases(out,aliases);
    }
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
    if(complete) k0::write_route_join_assignments(out);
    span("tl05",0,bases.programs[0]);
    render(k0::alpha_guard_reference(ordinary.fields.alpha,ordinary.fields.k,"label_AlphaNonZero",WavefrontSize::wave64));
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
    span("tl09",4,split.counts.full_count);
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
        const auto optimized=k0::emit_output_setup(reduction.accumulators,descriptors,split.tile,
            ordinary.fields,entry.bindings,OutputSetupRoute::OptimizedNoLoad,config);
        const auto epilogue_aliases=output_epilogue_aliases(optimized.epilogue);
        aliases.insert(aliases.end(),epilogue_aliases.begin(),epilogue_aliases.end());
        mark("tl07a_span_0_begin:\n");
        render(optimized.arguments);
        render(optimized.store.instructions);
        render(optimized.scale_and_bias);
        render(k0::emit_optimized_output(optimized,split.tile,ordinary.fields,config.macro_tile));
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
        span("tl10",1,k0::emit_workspace_stores(split,ordinary.fields,workspace,setup.accumulators,setup.store,config.macro_tile));
        span("tl07a",2,setup.scale_and_bias);
        mark("tl07a_ordinary_end:\n");
    };
    if(complete || stage==OutputStage::beta_active) {
        const auto output=k0::emit_output(reduction.accumulators,descriptors,split.tile,ordinary.fields,
                                          entry.bindings,config);
        render_ordinary_setup(output.setup);
        span("tl07b",0,output.ordinary.beta_zero);
        span("tl07c",0,output.ordinary.beta_active);
    } else if(direct_output) {
        const auto setup=k0::emit_output_setup(reduction.accumulators,descriptors,split.tile,
            ordinary.fields,entry.bindings,OutputSetupRoute::Ordinary,config);
        render_ordinary_setup(setup);
        if(stage==OutputStage::beta_zero) {
            span("tl07b",0,k0::emit_beta_zero_output(setup,split.tile,ordinary.fields,config.macro_tile));
            // The beta-active branch and shared output join are supplied by TL-07c.
            out<<k0::beta_active_label<<":\ns_endpgm\n"<<k0::ordinary_output_end<<":\n";
        }
    } else {
        const auto output=k0::emit_workspace_output(split,ordinary.fields,workspace,reduction.accumulators,config.macro_tile);
        out<<"tl10_store_begin:\n";
        render(output.coordinates.instructions);
        span("tl10",1,output.stores);
        out<<"tl10_store_end:\n";
    }
    render(k0::end_kernel_reference());
    if(stage==OutputStage::beta_active) out<<"tl07c_exit_end:\n";
}
}

void write_gsu_probe(std::ostream& out) {
    write_k0(out,OutputStage::workspace);
}

void write_output_setup_probe(std::ostream& out) {
    write_k0(out,OutputStage::setup);
}

void write_beta_zero_output_probe(std::ostream& out) {
    write_k0(out,OutputStage::beta_zero);
}

void write_beta_active_output_probe(std::ostream& out) {
    write_k0(out,OutputStage::beta_active);
}

}

namespace tensilelite::kernel {

result<generated> generate(const request& selection) {
    if(selection.processor!=k0_request.processor)
        return diagnostic{error_code::unsupported_target,"K0 requires gfx950"};
    if(selection.solution_index!=k0_request.solution_index)
        return diagnostic{error_code::unsupported_solution,"Only K0 solution zero is supported"};

    const auto& config=selection.options ? *selection.options : app::k0_configuration;
    const auto invalid=app::invalid_k0_configuration_field(config);
    if(!invalid.empty())
        return diagnostic{error_code::invalid_configuration,"Unsupported K0 "+std::string(invalid)};

    try {
        std::ostringstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        codegen::write_k0(out,codegen::OutputStage::complete,config);
        const auto layout=config.launch_layout;
        const auto descriptor=codegen::k0::reference_declarations(codegen::k0::kernel_symbol,config).kernel;
        return generated{{std::string(descriptor.symbol),
            {{layout.slots.begin(),layout.slots.end()},layout.payload_bytes,layout.segment_bytes,layout.segment_alignment},
            descriptor.registers,descriptor.group_segment_bytes,descriptor.private_segment_bytes,descriptor.max_workgroup_size},
            {"kernel.s",std::move(out).str()}};
    } catch(const std::exception& error) {
        return diagnostic{error_code::generation_failed,error.what()};
    }
}

}
