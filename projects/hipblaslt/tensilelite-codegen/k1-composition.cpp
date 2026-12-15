// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"

#include "app/k0-reference-assembly.hpp"
#include "app/k1-edge-output.hpp"
#include "app/k1-edge-shift.hpp"
#include "app/k1-pre-main.hpp"
#include "app/k1-read-addresses.hpp"
#include "app/k1-reduction-tail.hpp"
#include "app/k1-symbol.hpp"

namespace tensilelite::codegen {

KernelDescriptor write_k1_kernel(std::ostream& out,const kernel::configuration& config) {
    const auto entry=k1::write_entry_preamble(out,k1::kernel_symbol);
    const auto route=k0::emit_grouped_route(entry.bindings,config.macro_tile,k1::external_layout);
    const auto external=k0::emit_external_route(route.selected,route.packed_arguments,k1::external_layout);
    const auto launch=k1::make_launch_setup(entry,route.packed_arguments.fields,external);
    k1::write_ordinary_launch_setup(out,launch,entry);
    for(const auto* program:{&route.selected.instructions,&route.packed_arguments.instructions,&external.instructions})
        render_reference_program(out,*program,entry.aliases);
    k1::write_grouped_launch_setup(out,launch,entry,external);
    const auto tile=k1::write_tile_grid_setup(out,entry,launch.ordinary_grid,external);
    const auto reads=k1::make_read_address_setup(entry.bindings,tile,launch.ordinary_lds,external);
    k1::write_read_address_setup(out,reads,tile);
    k1::write_reduction_setup(out,tile.tile);

    auto tensors=k1::vector_tensors;
    for(unsigned side=0;side<tensors.size();++side) {
        tensors[side].descriptor.reg=reads.descriptors[side];
        tensors[side].vector_offsets.reg=reads.vector_offsets[side];
        tensors[side].local_write.reg=launch.ordinary_lds.write_addresses[side];
    }
    render_reference_program(out,emit_first_vector_prefetch(tensors,k1::main_inputs.loop_count,
        "label_ShadowInitStart"),tile.aliases);
    k1::write_pre_main(out,external,entry.bindings,tile.aliases);
    k1::write_main_reduction(out);
    k1::write_optimized_no_load(out);
    k1::write_optimized_output(out);
    k1::write_ordinary_no_load(out);
    k1::write_reduction_tail(out,k1::schedule.accumulators);

    k1::write_ordinary_output_arguments(out);
    render_reference_program(out,k1::emit_edge_accumulator_shift(k1::schedule.accumulators),tile.aliases);
    k1::write_ordinary_remap_coordinates(out);
    k1::write_remapped_workspace(out);
    k1::write_ordinary_output_setup(out);
    k1::write_ordinary_full_beta_zero(out);
    k1::write_ordinary_n_edge_beta_zero(out);
    k1::write_ordinary_m_edge_beta_zero(out);
    k1::write_ordinary_output_dispatch(out,true);
    k1::write_ordinary_full_beta_active(out);
    k1::write_ordinary_n_edge_beta_active(out);
    k1::write_ordinary_m_edge_beta_active(out);
    out<<"label_GW_End_2:\n";
    render_reference_program(out,k0::end_kernel_reference(),{});
    return k1::reference_declarations(k1::kernel_symbol,config).kernel;
}

}
