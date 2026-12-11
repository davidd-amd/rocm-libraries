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

struct K0Front {
    codegen::KernelEntryBindings entry;
    // The three runtime routes join with the same live register assignments.
    // Include the pointer-array slots so TL-05 emits its guarded path.
    codegen::RoutedArguments route;
    codegen::RawGrid grid; // Only the bindings remain after emitting both routes.
    codegen::RegisterName tiles_x,tiles_y;
};

namespace k0_front_detail {

inline bool same_register(codegen::Reg a,codegen::Reg b) {
    return a.bank==b.bank && a.first==b.first && a.width==b.width;
}

inline void check_alias(const codegen::KernelAssembly& assembly,codegen::RegisterName binding) {
    using namespace codegen;
    for (const auto& section:assembly.sections) {
        const auto* alias=std::get_if<ReferenceAlias>(&section);
        if (!alias || alias->name!=binding.name) continue;
        auto reg=std::optional<Reg>{};
        if (const auto* direct=std::get_if<Reg>(&alias->assignment)) reg=*direct;
        if (const auto* relative=std::get_if<RegisterOffset>(&alias->assignment))
            reg=relative->base.range.part(relative->offset);
        if (!reg || !same_register(*reg,binding.range))
            throw std::invalid_argument("K0 declaration does not match binding: "+std::string(binding.name));
        return;
    }
    throw std::invalid_argument("K0 declaration missing binding: "+std::string(binding.name));
}

inline void check_route_join(const codegen::KernelAssembly& aliases,const codegen::RoutedArgumentFields& ordinary,
    const codegen::RoutedArgumentFields& packed,const codegen::RoutedArgumentFields& external) {
    using Fields=codegen::RoutedArgumentFields;
    constexpr std::array fields{
        std::pair{"sgprSizeI",&Fields::m},std::pair{"sgprSizeJ",&Fields::n},
        std::pair{"sgprSizeK",&Fields::batch},std::pair{"sgprSizesSum",&Fields::k},
        std::pair{"sgprAddressA",&Fields::a},std::pair{"sgprAddressB",&Fields::b},
        std::pair{"sgprAddressC",&Fields::c},std::pair{"sgprAddressD",&Fields::d},
        std::pair{"sgprStridesA",&Fields::stride_a},std::pair{"sgprStridesB",&Fields::stride_b},
        std::pair{"sgprStridesC",&Fields::stride_c},std::pair{"sgprStridesD",&Fields::stride_d},
        std::pair{"sgprAlpha",&Fields::alpha},std::pair{"sgprBeta",&Fields::beta}};
    for (const auto& [name,field]:fields) {
        const auto range=ordinary.*field;
        if (!same_register(range,packed.*field) || !same_register(range,external.*field))
            throw std::invalid_argument("K0 route join register disagreement: "+std::string(name));
        check_alias(aliases,{name,range});
    }
}

} // namespace k0_front_detail

inline K0Front emit_reference_front(std::ostream& out,const K0ReferenceLayout& layout,
    std::vector<K0Region>* regions,const codegen::KernelConfiguration& config,
    const codegen::KernelDescriptor& descriptor,const auto& launch,const codegen::KernelEntry& entry,
    codegen::ReductionIndexInputs index_inputs,const codegen::ReductionIndexRegisters& index_registers,
    codegen::ArgumentForm ordinary_form,std::optional<codegen::Reg> wave_scratch=std::nullopt) {
    using namespace codegen;
    using k0_front_detail::check_alias;
    const auto& e=entry.bindings;
    if (wave_scratch) index_inputs.tile_count=StaticTileCount::scalar_pow2;
    const auto grid_arithmetic=wave_scratch ? UniformDivision::full_width_u32 : UniformDivision::historical_f32;
    const auto ordinary_indices=emit_reduction_indices(index_inputs,index_registers,false);
    const auto grouped_indices=emit_reduction_indices(index_inputs,index_registers,true);
    const RegisterName x{"sgprWorkGroup0",e.workgroups.range.part(0)};
    const RegisterName y{"sgprWorkGroup1",e.workgroups.range.part(1)};
    const RegisterName batch{"sgprWorkGroup2",e.workgroups.range.part(2)};
    const auto xcc=emit_xcc_remap({x,e.wgm,e.workgroup_count,"label_skip_WGMXCC","label_XCCG_nonzero"},
        {s(52),s(53),s(49),s(50),s(51),v(12,4)});
    const GridDecodeRegisters grid_regs{x,y,batch,s(16),v(12,2)};
    const auto ordinary=emit_grid_decode({x,ordinary_indices.tile_count_x,ordinary_indices.tile_count_y,e.gsu,grid_arithmetic},
        s(17),grid_regs,OrdinaryGridExit{k0_grouped_labels.route_join});
    const auto grouped=emit_grid_decode({x,grouped_indices.tile_count_x,grouped_indices.tile_count_y,e.gsu,grid_arithmetic},
        s(17),grid_regs,GroupedGridExit{index_inputs.free_sizes,"label_EarlyStop_if_wg_exceed","label_NoEarlyStop_wgExceed"});

    auto route=k0_ordinary_routed_arguments(e,ordinary_form);
    const auto allocated=resolve_k0_grouped_registers(e);
    const auto& record=external_layout(config.arguments);
    const GroupedStrides strides{k0_packed_record.record_bytes(),record.record_bytes};
    const auto selected=wave_scratch
        ? emit_k0_product_grouped_selection(e,strides,allocated.selection,*wave_scratch,config.tile,
            (wave_scratch->width-GroupedWaveSearch::temporary_words)/GroupedWaveSearch::dimension_words)
        : emit_grouped_selection(e,strides,allocated.selection,k0_grouped_labels,config.tile);
    const auto packed=emit_grouped_arguments(selected,k0_packed_record,allocated.packed);
    const auto external=emit_external_arguments(selected,selected.table_base,record,
        k0_external_registers(allocated.packed.fields));
    k0_front_detail::check_route_join(layout.entry_aliases,route.fields,packed.fields,external.fields);
    for (auto binding:{x,y,batch,e.argument_base,e.wgm,e.stagger,e.gsu,e.arg_type,e.serial,
            ordinary_indices.tile_count_x,ordinary_indices.tile_count_y,grouped_indices.tile_count_x,grouped_indices.tile_count_y})
        check_alias(layout.entry_aliases,binding);

    K0Source source(out,regions);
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

inline K0Front emit_k0_front(std::ostream& out,const K0ReferenceLayout& layout,std::vector<K0Region>* regions=nullptr,
    const codegen::KernelConfiguration& config=ordinary_gfx950,
    std::string_view symbol=k0_reference_symbol,std::optional<codegen::Reg> wave_scratch=std::nullopt) {
    auto entry_inputs=k0_entry_inputs;
    entry_inputs.lds_bytes=config.lds_bytes;
    auto registers=k0_entry_registers;
    registers.serial.range=resolve_k0_reduction_geometry(config).serial();
    const auto entry=codegen::emit_kernel_entry(entry_inputs,registers);
    auto descriptor=configure_descriptor(k0_reference_descriptor,config);
    descriptor.symbol=symbol;
    return emit_reference_front(out,layout,regions,config,descriptor,
        k0_launch_argument_layout,entry,configure_k0_indices(entry.bindings,config),
        k0_reduction_index_registers(),codegen::ArgumentForm::PointerArray,wave_scratch);
}

} // namespace tensilelite::app
