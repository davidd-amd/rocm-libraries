// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../grouped-arguments.hpp"
#include "../register-allocation.hpp"
#include "k0-entry.hpp"

namespace tensilelite::app {

inline constexpr codegen::PackedRecordLayout k0_packed_record=[] {
    // Packed records omit the four launch header dwords and the four
    // ordinary pointer-array offsets. Preserve the underlying field list.
    std::array<codegen::Argument,25> fields{};
    std::copy_n(k0_launch_fields.begin()+4,fields.size(),fields.begin());
    codegen::PackedRecordLayout layout{codegen::make_packed_launch_argument_layout(fields)};
    codegen::grouped_detail::validate_layout(layout);
    return layout;
}();

static_assert(k0_packed_record.record_bytes()==124);
static_assert(k0_packed_record.fields.find("A").offset==16);
static_assert(k0_packed_record.fields.find("strideC0").offset==80);
static_assert(!codegen::KernelEntryBindings::uses_inline_arguments(codegen::ArgumentForm::GroupedPacked));

inline constexpr codegen::GroupedLabels k0_grouped_labels{
    k0_entry_inputs.labels.grouped,"label_IsExternalValid","label_IsExternalValidEnd",
    "label_Loop_GemmCount","label_wgTable_noLoadLoop","label_FOUND","label_LoadExternalStruct",
    "label_LoadExternalStructEnd","label_MultiGemmEnd"
};

struct K0GroupedRegisters {
    codegen::GroupedSelectionRegisters selection;
    codegen::PackedLoadRegisters packed;
};

inline K0GroupedRegisters resolve_k0_grouped_registers(const codegen::KernelEntryBindings& entry) {
    using namespace codegen;
    constexpr auto bank=RegisterBank::sgpr;
    const std::array<RegisterRole,12> roles{{
        {"walk_base",bank,2,2,{0,2},48},
        {"dimensions",bank,4,4,{0,3},24},
        {"position",bank,1,1,{0,1},14},
        {"route",bank,1,1,{0,1},16},
        {"record_stride",bank,1,1,{0,1},15},
        {"walk_offset",bank,1,1,{0,1},54},
        {"cumulative",bank,1,1,{0,1},55},
        {"problem_tiles",bank,1,1,{0,1},52},
        {"tiles_n",bank,1,1,{0,1},53},
        {"remainder",bank,1,1,{0,1},50},
        {"packed_main",bank,16,4,{2,3},28},
        {"packed_tail",bank,2,2,{2,3},44},
    }};
    const auto live=grouped_detail::live_entry(entry);
    std::array<ReservedRange,live.size()> reserved{};
    for (std::size_t i=0;i<live.size();++i)
        reserved[i]={bank,live[i].first,live[i].width,{0,3}};
    const auto allocated=allocate_registers(roles,{96,0,0},{reserved,{},{}});
    const auto reg=[&](std::string_view name) { return allocated.reg(name); };
    const auto dims=reg("dimensions"), main=reg("packed_main");
    const auto pair=[&](unsigned offset) { return s(main.part(offset).first,2); };
    return {
        {reg("walk_base"),dims,reg("position"),reg("route"),reg("record_stride"),
            reg("walk_offset"),reg("cumulative"),reg("problem_tiles"),reg("tiles_n"),reg("remainder")},
        {{dims.part(0),dims.part(1),dims.part(2),dims.part(3),
            pair(0),pair(2),pair(12),pair(10),pair(4),pair(6),reg("packed_tail"),pair(14),
            main.part(8),main.part(9)}}
    };
}

} // namespace tensilelite::app
