// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../external-arguments.hpp"
#include "../register-allocation.hpp"
#include "k0-entry.hpp"
#include "k0-grouped-layout.hpp"

namespace tensilelite::codegen::k0 {
inline GroupedRouteNames grouped_names() {
    const auto entry=entry_inputs();
    return {entry.labels.multi_gemm,"label_IsExternalValid","label_IsExternalValidEnd",
        "label_wgTable_noLoadLoop","label_Loop_GemmCount","label_FOUND","label_LoadExternalStruct",
        "label_LoadExternalStructEnd","label_MultiGemmEnd",entry.aliases.kernarg,
        entry.aliases.workgroups,entry.aliases.argument_type,entry.aliases.gsu};
}

struct GroupedRoute {
    GroupedSelection selected;
    RoutedArguments packed_arguments;
};

inline GroupedRoute emit_grouped_route(const KernelEntryBindings& entry,
                                      std::array<unsigned,2> macro_tile=app::k0_configuration.macro_tile,
                                      const ExternalRecordLayout& record=external_layout) {
    const auto workgroup=entry.workgroups.part(0);
    const auto bank=RegisterBank::sgpr;
    constexpr LiveInterval route_live{0,1};
    const std::array roles{
        RegisterRole{"type_check_scratch",bank,1,1,route_live,16},
        RegisterRole{"next_record_ordinal",bank,1,1,route_live,14},
        RegisterRole{"record_stride",bank,1,1,route_live,15},
        RegisterRole{"dimensions",bank,4,4,{0,2},24},
        RegisterRole{"table_cursor",bank,2,2,{0,2},48},
        RegisterRole{"record_offset",bank,1,1,route_live,54},
        RegisterRole{"accumulated_workgroups",bank,1,1,route_live,55},
        RegisterRole{"problem_workgroups",bank,1,1,route_live,52},
        RegisterRole{"tiles_n",bank,1,1,route_live,53},
        RegisterRole{"tile_remainder",bank,1,1,route_live,50},
        RegisterRole{"packed_primary",bank,16,4,{2,2},28},
        RegisterRole{"packed_c_strides",bank,2,2,{2,2},44},
    };
    const std::array reserved{
        ReservedRange{bank,entry.kernarg.first,entry.kernarg.width,{0,2}},
        ReservedRange{bank,entry.workgroups.first,entry.workgroups.width,{0,2}},
        ReservedRange{bank,entry.gemm_count.first,1,{0,2}},
        ReservedRange{bank,entry.argument_type.first,1,{0,2}},
        ReservedRange{bank,entry.split_config.first,1,{0,2}},
    };
    const auto allocation=allocate_registers(roles,{102,128,128},{reserved,{},{}});
    const GroupedSelectionRegisters scratch{
        allocation.reg(0),allocation.reg(1),allocation.reg(2),allocation.reg(3),allocation.reg(4),
        allocation.reg(5),allocation.reg(6),allocation.reg(7),allocation.reg(8),allocation.reg(9)};
    const PackedLoadRegisters outputs{allocation.reg(3),allocation.reg(10),allocation.reg(11)};
    const auto names=grouped_names();
    const LaunchHeaderBindings header{entry.gemm_count,entry.argument_type,entry.split_config};
    auto selected=emit_grouped_selection(header,workgroup,entry.kernarg,scratch,grouped_layout,
                                         record.stride,names,macro_tile);
    auto packed=emit_grouped_arguments(selected,grouped_layout,outputs,names);
    return {std::move(selected),std::move(packed)};
}
inline RoutedArguments emit_external_route(const GroupedSelection& selection,
                                           const RoutedArguments& packed,
                                           const ExternalRecordLayout& record=external_layout) {
    const auto& fields=packed.fields;
    return emit_external_arguments(selection,selection.table_base,record,{
        selection.table_base,selection.problem_index,
        {fields.d,"sgprAddressD"},{fields.c,"sgprAddressC"},
        {fields.a,"sgprAddressA"},{fields.b,"sgprAddressB"},
        {s(fields.stride_d0.first,2),"sgprStridesD"},{s(fields.stride_c0.first,2),"sgprStridesC"},
        {s(fields.stride_a0.first,2),"sgprStridesA"},{s(fields.stride_b0.first,2),"sgprStridesB"},
        {fields.alpha,"sgprAlpha"},fields.beta},grouped_names());
}
}
