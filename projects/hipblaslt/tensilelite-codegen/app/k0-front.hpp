// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-batch-transport.hpp"
#include "k0-external-arguments.hpp"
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
    codegen::register_name tiles_x, tiles_y;
};

namespace k0_front_detail {

inline bool same_register(codegen::register_operand a, codegen::register_operand b) {
    return a.bank==b.bank && a.first==b.first && a.width==b.width;
}

inline void check_alias(const codegen::kernel_assembly& assembly, codegen::register_name binding) {
    using namespace codegen;
    for (const auto& section:assembly.sections) {
        const auto* alias=std::get_if<reference_alias>(&section);
        if (!alias || alias->name!=binding.name) continue;
        auto reg=std::optional<register_operand>{};
        if (const auto* direct=std::get_if<register_operand>(&alias->assignment)) reg=*direct;
        if (const auto* relative=std::get_if<register_offset>(&alias->assignment))
            reg=relative->base.range.part(relative->offset);
        if (!reg || !same_register(*reg, binding.range))
            throw std::invalid_argument("K0 declaration does not match binding: "+std::string(binding.name));
        return;
    }
    throw std::invalid_argument("K0 declaration missing binding: "+std::string(binding.name));
}

inline void check_route_join(const codegen::kernel_assembly& aliases, const codegen::routed_argument_fields& ordinary,
    const codegen::routed_argument_fields& packed, const codegen::routed_argument_fields& external) {
    using routed_field=codegen::routed_argument_fields;
    constexpr std::array fields{
        std::pair{"sgprSizeI", &routed_field::m}, std::pair{"sgprSizeJ", &routed_field::n},
        std::pair{"sgprSizeK", &routed_field::batch}, std::pair{"sgprSizesSum", &routed_field::k},
        std::pair{"sgprAddressA", &routed_field::a}, std::pair{"sgprAddressB", &routed_field::b},
        std::pair{"sgprAddressC", &routed_field::c}, std::pair{"sgprAddressD", &routed_field::d},
        std::pair{"sgprStridesA", &routed_field::stride_a}, std::pair{"sgprStridesB", &routed_field::stride_b},
        std::pair{"sgprStridesC", &routed_field::stride_c}, std::pair{"sgprStridesD", &routed_field::stride_d},
        std::pair{"sgprAlpha", &routed_field::alpha}, std::pair{"sgprBeta", &routed_field::beta}};
    for (const auto& [name, field]:fields) {
        const auto range=ordinary.*field;
        if (!same_register(range, packed.*field) || !same_register(range, external.*field))
            throw std::invalid_argument("K0 route join register disagreement: "+std::string(name));
        check_alias(aliases, {name, range});
    }
}

} // namespace k0_front_detail

struct k0_front_grid_bindings {
    codegen::reduction_index_inputs indices;
    codegen::grid_inputs grid;
    codegen::grid_decode_registers registers;
    codegen::xcc_remap_inputs xcc;
    codegen::xcc_remap_registers xcc_registers;
};

inline k0_front_grid_bindings bind_k0_front_grid(const codegen::kernel_entry_bindings& e,
    codegen::reduction_index_inputs indices, const codegen::reduction_index_registers& index_registers,
    k0_source_profile profile) {
    using namespace codegen;
    const bool product=profile==k0_source_profile::product;
    if (product) indices.tile_count=static_tile_count::scalar_pow2;
    const auto arithmetic=product ? uniform_division::full_width_u32 : uniform_division::historical_f32;
    const register_name x{"sgprWorkGroup0", e.workgroups.range.part(0)};
    const register_name y{"sgprWorkGroup1", e.workgroups.range.part(1)};
    const register_name batch{"sgprWorkGroup2", e.workgroups.range.part(2)};
    const xcc_remap_inputs xcc{x, e.wgm, e.workgroup_count, "label_skip_WGMXCC", "label_XCCG_nonzero"};
    const xcc_remap_registers xcc_registers{make_scalar_register_operand(register_index{52}), make_scalar_register_operand(register_index{53}),
        make_scalar_register_operand(register_index{49}), make_scalar_register_operand(register_index{50}),
        make_scalar_register_operand(register_index{51}), make_vector_register_operand(register_index{12}, register_count{4})};
    const grid_decode_registers registers{x, y, batch, make_scalar_register_operand(register_index{16}),
        make_vector_register_operand(register_index{12}, register_count{2})};
    return {indices, {x, index_registers.tile_count[0], index_registers.tile_count[1], e.gsu, arithmetic},
        registers, xcc, xcc_registers};
}

struct k0_front_entry_bindings {
    codegen::kernel_entry_inputs inputs;
    codegen::kernel_entry_registers registers;
    codegen::kernel_descriptor descriptor;
};

inline k0_front_entry_bindings bind_k0_front_entry(const codegen::kernel_configuration& config,
    std::string_view symbol, codegen::amdgpu_target target=codegen::gfx950_target) {
    auto entry_inputs=k0_entry_inputs;
    entry_inputs.lds_bytes=config.lds_bytes;
    auto registers=k0_entry_registers;
    registers.serial.range=resolve_k0_reduction_geometry(config).serial();
    auto descriptor=configure_descriptor(k0_reference_descriptor, config);
    descriptor.symbol=symbol;
    descriptor.target = target;
    return {entry_inputs, registers, descriptor};
}

} // namespace tensilelite::app
