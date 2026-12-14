// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../batch-transport.hpp"
#include "../register-allocation.hpp"
#include "k0-entry.hpp"
#include "k0-reduction-geometry.hpp"
#include "k0-source.hpp"

namespace tensilelite::app {

inline codegen::routed_arguments k0_ordinary_routed_arguments(
    const codegen::kernel_entry_bindings& entry, codegen::argument_form form) {
    using namespace codegen;
    if (!kernel_entry_bindings::uses_inline_arguments(form))
        throw std::invalid_argument("expected an ordinary launch argument form");
    const auto payload=entry.inline_payload;
    entry_detail::scalar(payload, 22);
    const auto pair=[&](unsigned offset) { return make_scalar_register_operand(register_index{payload.part(offset).first}, register_count{2}); };
    routed_arguments result{{}, form,
        {payload.part(0), payload.part(1), payload.part(2), payload.part(3),
            pair(4), pair(6), pair(16), pair(14), pair(8), pair(10), pair(20), pair(18),
            payload.part(12), payload.part(13)}, std::nullopt, std::nullopt};
    if (form==argument_form::pointer_array) {
        constexpr auto header_tail=k0_launch_argument_layout.find("numWG");
        constexpr auto header_bytes=header_tail.offset+bytes(header_tail.argument.type);
        constexpr auto payload_slot=[](std::string_view name) consteval {
            auto slot=k0_launch_argument_layout.find(name);
            if (slot.offset<header_bytes) throw std::invalid_argument("pointer offset inside launch header");
            slot.offset-=header_bytes;
            return slot;
        };
        result.pointer_array_offsets=pointer_array_offset_table{entry.argument_base,
            payload_slot("batchOffsetD"), payload_slot("batchOffsetC"),
            payload_slot("batchOffsetA"), payload_slot("batchOffsetB")};
    }
    return result;
}

inline codegen::batch_address_inputs k0_batch_inputs(const codegen::kernel_entry_bindings& entry,
    k0_source_profile profile=k0_source_profile::historical) {
    using namespace codegen;
    batch_address_inputs inputs{
        entry.arg_type, entry.gsu, {"sgprWorkGroup0", entry.workgroups.range.part(0)},
        {"sgprWorkGroup1", entry.workgroups.range.part(1)},
        {"sgprWorkGroup2", entry.workgroups.range.part(2)},
        {"sgprSizeI", "sgprSizeJ", "sgprSizeL"},
        "sgprSizesSum", "label_Skip_Address_Prepad_For_Pointer_Array",
        {{{"sgprAddressA", "sgprStrideA0I", "sgprStrideAK"},
          {"sgprAddressB", "sgprStrideBL", "sgprStrideBK"},
          {"sgprAddressC", "sgprStrideC1J", "sgprStrideCK"},
          {"sgprAddressD", "sgprStrideD1J", "sgprStrideDK"}}},
        {{{"label_StridedBatchedGemmLoadA", "label_StridedBatchedGemmLoadA_End"},
          {"label_StridedBatchedGemmLoadB", "label_StridedBatchedGemmLoadB_End"}}},
        {{{"label_ArgTypeCheckC", "label_RegularSrdInitializationC", "label_GeneralBatchedGemmSrdInitiationC",
           "label_GeneralBatchedGemmSrdInitiationC_End", "label_StridedBatchedGemmLoadC",
           "label_GeneralBatchedGemmLoadC", "label_GeneralBatchedGemmLoadC_End"},
          {"label_ArgTypeCheckD", "label_RegularSrdInitializationD", "label_GeneralBatchedGemmSrdInitiationD",
           "label_GeneralBatchedGemmSrdInitiationD_End", "label_StridedBatchedGemmLoadD",
           "label_GeneralBatchedGemmLoadD", "label_GeneralBatchedGemmLoadD_End"}}},
        {{{"constStrideAL", 1}, {"constStrideB1J", 1}}},
        {"MT1", 32}, {"BufferLimit", 0xffffffff}, {"BufferOOB", 0xfffff000}, {"Srd127_96", 0x20000},
        32, {2, 2}, 1, {8, 8},
    };
    if (profile==k0_source_profile::product) {
        inputs.store_init_split_encoding=split_argument_encoding::version3;
        inputs.argument_type_bits=argument_type_bit_layout::internal_flags;
    }
    return inputs;
}

inline codegen::batch_address_registers resolve_k0_batch_registers(
    const k0_reduction_geometry& geometry=resolve_k0_reduction_geometry(ordinary_gfx950)) {
    using namespace codegen;
    constexpr auto sc=register_bank::sgpr, vg=register_bank::vgpr;
    const auto scratch=geometry.scalar_scratch().first;
    const auto a_offsets=geometry.loads[0]-1, b_offsets=geometry.loads[1]-1;
    const std::array roles{
        register_role{"split_offset", sc, 2, 2, {0, 4}, 16},
        register_role{"tile_offset", sc, 2, 2, {1, 4}, 18},
        register_role{"read_guard", sc, 1, 1, {2, 4}, 20},
        register_role{"v_scratch", vg, 1, 1, {4, 4}, 12},
        register_role{"store_scratch", sc, 2, 2, {5, 5}, scratch},
        register_role{"store_coordinate", sc, 1, 1, {5, 5}, scratch+2},
        register_role{"store_guard", sc, 1, 1, {5, 5}, scratch+3},
        register_role{"sgprSrdA", sc, 4, 4, {2, 5}, 48},
        register_role{"sgprSrdB", sc, 4, 4, {4, 5}, 52},
        register_role{"sgprShadowLimitA", sc, 2, 2, {2, 5}, 56},
        register_role{"sgprShadowLimitB", sc, 2, 2, {4, 5}, 58},
        register_role{"vgprGlobalReadOffsetA", vg, 1, 1, {4, 5}, 0},
        register_role{"vgprGlobalReadOffsetB", vg, 1, 1, {4, 5}, 1},
        register_role{"sgprScalarGlobalReadOffsetA", sc, a_offsets, 1, {4, 5}, 66},
        register_role{"sgprScalarGlobalReadOffsetB", sc, b_offsets, 1, {4, 5}, 66+a_offsets},
        register_role{"a_lane_tile", vg, 1, 1, {1, 4}, 6},
        register_role{"a_lane_unroll", vg, 1, 1, {1, 4}, 7},
        register_role{"b_lane_tile", vg, 1, 1, {1, 4}, 8},
        register_role{"b_lane_unroll", vg, 1, 1, {1, 4}, 9},
        register_role{"sgprSrdC", sc, 4, 4, {5, 5}, 20},
        register_role{"sgprSrdD", sc, 4, 4, {5, 5}, 16},
        register_role{"sgprGSULog2BpeC", sc, 1, 1, {1, 5}, 8},
        register_role{"sgprGSULog2BpeD", sc, 1, 1, {1, 5}, 9},
    };
    const auto allocation=allocate_registers(roles, {96, 128, 0});
    const auto reg=[&](std::string_view name) { return allocation.reg(name); };
    const auto named=[&](std::string_view name) { return register_name{name, reg(name)}; };
    return {
        reg("split_offset"), reg("tile_offset"), reg("read_guard"), reg("v_scratch"),
        reg("store_scratch"), reg("store_coordinate"), reg("store_guard"),
        {{{named("sgprSrdA"), named("sgprShadowLimitA"), named("vgprGlobalReadOffsetA"),
           named("sgprScalarGlobalReadOffsetA"), reg("a_lane_tile"), reg("a_lane_unroll")},
          {named("sgprSrdB"), named("sgprShadowLimitB"), named("vgprGlobalReadOffsetB"),
           named("sgprScalarGlobalReadOffsetB"), reg("b_lane_tile"), reg("b_lane_unroll")}}},
        {{{named("sgprSrdC"), named("sgprGSULog2BpeC")},
          {named("sgprSrdD"), named("sgprGSULog2BpeD")}}},
    };
}

inline codegen::kernel_assembly k0_batch_aliases(const codegen::routed_arguments& args,
    const codegen::batch_address_inputs& in, const codegen::batch_address_registers& r) {
    using namespace codegen;
    kernel_assembly out;
    const auto alias=[&](register_name item) { out.sections.emplace_back(reference_alias{item.name, item.range}); };
    const auto imm=[&](symbolic_integer item) { out.sections.emplace_back(reference_alias{item.name, reference_integer{item.value}}); };
    const auto& f=args.fields;
    for (const auto value:{in.arg_type, in.gsu, in.mapped_x, in.mapped_y, in.batch_index,
            register_name{in.extent_aliases[0], f.m}, register_name{in.extent_aliases[1], f.n},
            register_name{in.extent_aliases[2], f.k}, register_name{in.reduction_guard_alias, f.k}})
        alias(value);
    if (args.pointer_array_offsets) alias(args.pointer_array_offsets->argument_base);
    const std::array addresses{f.a, f.b, f.c, f.d};
    const std::array strides{f.stride_a, f.stride_b, f.stride_c, f.stride_d};
    for (unsigned i=0;i<addresses.size();++i) {
        alias({in.tensors[i].address, addresses[i]});
        alias({in.tensors[i].leading_stride, strides[i].part(0)});
        alias({in.tensors[i].batch_stride, strides[i].part(1)});
    }
    for (const auto& value:r.reads)
        for (const auto item:{value.descriptor, value.shadow_limit, value.lane_offset, value.scalar_offsets}) alias(item);
    for (const auto& value:r.stores)
        for (const auto item:{value.descriptor, value.element_shift}) alias(item);
    for (const auto constant:{in.unit_strides[0], in.unit_strides[1], in.macro_tile_y,
            in.buffer_limit, in.buffer_oob, in.srd_control})
        imm(constant);
    return out;
}

} // namespace tensilelite::app
