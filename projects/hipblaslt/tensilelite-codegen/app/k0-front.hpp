// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-batch-transport.hpp"
#include "k0-external-arguments.hpp"
#include "k0-grouped-wave-search.hpp"
#include "k0-reference-layout.hpp"
#include "k0-source.hpp"
#include "kernel-configurations.hpp"
#include "../launch-mapping.hpp"
#include "../reduction-indices.hpp"

namespace tensilelite::app {

struct k0_front {
    codegen::kernel_entry_bindings entry;
    // The three runtime routes join with the same live register assignments.
    // Include the pointer-array slots so TL-05 emits its guarded path.
    codegen::routed_arguments route;
    codegen::raw_grid grid; // Only the bindings remain after emitting both routes.
    codegen::register_name tiles_x,tiles_y;
};

namespace k0_front_detail {

inline bool same_register(codegen::register_operand a,codegen::register_operand b) {
    return a.bank==b.bank && a.first==b.first && a.width==b.width;
}

inline void check_alias(const codegen::kernel_assembly& assembly,codegen::register_name binding) {
    using namespace codegen;
    for (const auto& section:assembly.sections) {
        const auto* alias=std::get_if<reference_alias>(&section);
        if (!alias || alias->name!=binding.name) continue;
        auto reg=std::optional<register_operand>{};
        if (const auto* direct=std::get_if<register_operand>(&alias->assignment)) reg=*direct;
        if (const auto* relative=std::get_if<register_offset>(&alias->assignment))
            reg=relative->base.range.part(relative->offset);
        if (!reg || !same_register(*reg,binding.range))
            throw std::invalid_argument("K0 declaration does not match binding: "+std::string(binding.name));
        return;
    }
    throw std::invalid_argument("K0 declaration missing binding: "+std::string(binding.name));
}

inline void check_route_join(const codegen::kernel_assembly& aliases,const codegen::routed_argument_fields& ordinary,
    const codegen::routed_argument_fields& packed,const codegen::routed_argument_fields& external) {
    using routed_field=codegen::routed_argument_fields;
    constexpr std::array fields{
        std::pair{"sgprSizeI",&routed_field::m},std::pair{"sgprSizeJ",&routed_field::n},
        std::pair{"sgprSizeK",&routed_field::batch},std::pair{"sgprSizesSum",&routed_field::k},
        std::pair{"sgprAddressA",&routed_field::a},std::pair{"sgprAddressB",&routed_field::b},
        std::pair{"sgprAddressC",&routed_field::c},std::pair{"sgprAddressD",&routed_field::d},
        std::pair{"sgprStridesA",&routed_field::stride_a},std::pair{"sgprStridesB",&routed_field::stride_b},
        std::pair{"sgprStridesC",&routed_field::stride_c},std::pair{"sgprStridesD",&routed_field::stride_d},
        std::pair{"sgprAlpha",&routed_field::alpha},std::pair{"sgprBeta",&routed_field::beta}};
    for (const auto& [name,field]:fields) {
        const auto range=ordinary.*field;
        if (!same_register(range,packed.*field) || !same_register(range,external.*field))
            throw std::invalid_argument("K0 route join register disagreement: "+std::string(name));
        check_alias(aliases,{name,range});
    }
}

} // namespace k0_front_detail

inline k0_front emit_reference_front(std::ostream& out,const k0_reference_layout_data& layout,
    std::vector<k0_region>* regions,const codegen::kernel_configuration& config,
    const codegen::kernel_descriptor& descriptor,const auto& launch,const codegen::kernel_entry& entry,
    codegen::reduction_index_inputs index_inputs,const codegen::reduction_index_registers& index_registers,
    codegen::argument_form ordinary_form,std::optional<codegen::register_operand> wave_scratch=std::nullopt) {
    using namespace codegen;
    using k0_front_detail::check_alias;
    const auto& e=entry.bindings;
    if (wave_scratch) index_inputs.tile_count=static_tile_count::scalar_pow2;
    const auto grid_arithmetic=wave_scratch ? uniform_division::full_width_u32 : uniform_division::historical_f32;
    const auto ordinary_indices=emit_reduction_indices(index_inputs,index_registers,false);
    const auto grouped_indices=emit_reduction_indices(index_inputs,index_registers,true);
    const register_name x{"sgprWorkGroup0",e.workgroups.range.part(0)};
    const register_name y{"sgprWorkGroup1",e.workgroups.range.part(1)};
    const register_name batch{"sgprWorkGroup2",e.workgroups.range.part(2)};
    const auto xcc=emit_xcc_remap({x,e.wgm,e.workgroup_count,"label_skip_WGMXCC","label_XCCG_nonzero"},
        {make_scalar_register_operand(register_index{52}),make_scalar_register_operand(register_index{53}),make_scalar_register_operand(register_index{49}),make_scalar_register_operand(register_index{50}),make_scalar_register_operand(register_index{51}),make_vector_register_operand(register_index{12},register_count{4})});
    const grid_decode_registers grid_regs{x,y,batch,make_scalar_register_operand(register_index{16}),make_vector_register_operand(register_index{12},register_count{2})};
    const auto ordinary=emit_grid_decode({x,ordinary_indices.tile_count_x,ordinary_indices.tile_count_y,e.gsu,grid_arithmetic},
        make_scalar_register_operand(register_index{17}),grid_regs,ordinary_grid_exit{k0_grouped_labels.route_join});
    const auto grouped=emit_grid_decode({x,grouped_indices.tile_count_x,grouped_indices.tile_count_y,e.gsu,grid_arithmetic},
        make_scalar_register_operand(register_index{17}),grid_regs,grouped_grid_exit{index_inputs.free_sizes,"label_EarlyStop_if_wg_exceed","label_NoEarlyStop_wgExceed"});

    auto route=k0_ordinary_routed_arguments(e,ordinary_form);
    const auto allocated=resolve_k0_grouped_registers(e);
    const auto& record=external_layout(config.arguments);
    const grouped_strides strides{k0_packed_record.record_bytes(),record.record_bytes};
    const auto selected=wave_scratch
        ? emit_k0_product_grouped_selection(e,strides,allocated.selection,*wave_scratch,config.tile,
            (wave_scratch->width-grouped_wave_search::temporary_words)/grouped_wave_search::dimension_words)
        : emit_grouped_selection(e,strides,allocated.selection,k0_grouped_labels,config.tile);
    const auto packed=emit_grouped_arguments(selected,k0_packed_record,allocated.packed);
    const auto external=emit_external_arguments(selected,selected.table_base,record,
        k0_external_registers(allocated.packed.fields));
    k0_front_detail::check_route_join(layout.entry_aliases,route.fields,packed.fields,external.fields);
    for (auto binding:{x,y,batch,e.argument_base,e.wgm,e.stagger,e.gsu,e.arg_type,e.serial,
            ordinary_indices.tile_count_x,ordinary_indices.tile_count_y,grouped_indices.tile_count_x,grouped_indices.tile_count_y})
        check_alias(layout.entry_aliases,binding);

    k0_source source(out,regions);
    source.append("TL-14d","heading",layout.heading);
    source.write("TL-04b","launch_descriptor",[&](std::ostream& stream) {
        emit_launch_descriptor(stream,descriptor,launch);
    });
    source.append("TL-14d","configuration",layout.config);
    source.write("TL-04b","kernel_metadata",[&](std::ostream& stream) {
        emit_launch_metadata(stream,descriptor,launch);
    });
    source.append("TL-14d","entry_aliases",layout.entry_aliases);
    source.write("TL-03a","entry_prologues", [&](std::ostream& stream) {
        for (const auto* section:{&entry.legacy,&entry.preload,&entry.common})
            stream << render_reference_assembly(*section);
    });
    source.append("TL-08a","xcc_remap",xcc);
    source.append("TL-03a","ordinary_dispatch",entry.dispatch);
    source.append("TL-07","ordinary_lds_indices",ordinary_indices.instructions);
    source.append("TL-08a","ordinary_grid_decode",ordinary.instructions);
    source.write("TL-03","grouped_selection_and_packed_loads",[&](std::ostream& stream) {
        stream << render_reference_assembly(selected.instructions) << render_reference_assembly(packed.instructions);
    });
    source.append("TL-04a","external_loads",external.instructions);
    source.append("TL-07","grouped_lds_indices",grouped_indices.instructions);
    source.append("TL-03a","grouped_early_stop",entry.grouped_early_stop);
    source.append("TL-08a","grouped_grid_decode",grouped.instructions);
    source.append("TL-03","argument_route_join",emit_grouped_route_join(selected.labels));
    source.append("TL-14d","route_join_aliases",layout.join_aliases);
    return {e,std::move(route),{{},ordinary.x,ordinary.y,ordinary.batch},ordinary_indices.tile_count_x,ordinary_indices.tile_count_y};
}

inline k0_front emit_k0_front(std::ostream& out,const k0_reference_layout_data& layout,std::vector<k0_region>* regions=nullptr,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    std::string_view symbol=k0_reference_symbol,std::optional<codegen::register_operand> wave_scratch=std::nullopt) {
    auto entry_inputs=k0_entry_inputs;
    entry_inputs.lds_bytes=config.lds_bytes;
    auto registers=k0_entry_registers;
    registers.serial.range=resolve_k0_reduction_geometry(config).serial();
    const auto entry=codegen::emit_kernel_entry(entry_inputs,registers);
    auto descriptor=configure_descriptor(k0_reference_descriptor,config);
    descriptor.symbol=symbol;
    return emit_reference_front(out,layout,regions,config,descriptor,
        k0_launch_argument_layout,entry,configure_k0_indices(entry.bindings,config),
        k0_reduction_index_registers(),codegen::argument_form::pointer_array,wave_scratch);
}

} // namespace tensilelite::app
