// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reduction-geometry.hpp"

#include "kernel-configurations.hpp"
#include "k0-descriptor.hpp"
#include "../entry.hpp"
#include "../reference-assembly.hpp"
#include "../register-allocation.hpp"

#include <span>

namespace tensilelite::app {

struct k0_reference_layout_data {
    codegen::kernel_assembly heading, config, entry_aliases, join_aliases;
    codegen::kernel_assembly alpha_guard, begin_tile, end_tile, trailer;
};

namespace k0_reference_layout_detail {

namespace c=tensilelite::codegen;

struct pin { std::string_view name; unsigned first, width, alignment; };

// Absolute assignments from the original writer's allocation order. Separate
// declaration markers do not reserve physical registers (serialized ValuC and MX).
inline constexpr pin early_scalar[]={
    {"sgprKernArgAddress", 0, 2, 2}, {"sgprWorkGroup0", 2, 1, 1}, {"sgprWorkGroup1", 3, 1, 1},
    {"sgprWorkGroup2", 4, 1, 1}, {"sgprArgType", 5, 1, 1}, {"sgprGSUSumIdx", 6, 2, 2},
    {"sgprGSULog2BpeC", 8, 1, 1}, {"sgprGSULog2BpeD", 9, 1, 1}, {"sgprStaggerU", 10, 1, 1},
    {"sgprWGM", 11, 1, 1}, {"sgprLoopCounterL", 12, 1, 1}, {"sgprOrigLoopCounter", 13, 1, 1},
    {"sgprSrdD", 16, 4, 4}, {"sgprSrdC", 20, 4, 4}, {"sgprNumWorkGroups0", 14, 1, 1},
    {"sgprNumWorkGroups1", 15, 1, 1}, {"sgprSizesFree", 24, 3, 1}, {"sgprSizesSum", 27, 1, 1},
    {"sgprAddressA", 28, 2, 2}, {"sgprAddressB", 30, 2, 2}, {"sgprStridesA", 32, 2, 2},
    {"sgprStridesB", 34, 2, 2}, {"sgprAlpha", 36, 1, 1}, {"sgprBeta", 37, 1, 1},
    {"sgprAddressD", 38, 2, 2}, {"sgprAddressC", 40, 2, 2}, {"sgprStridesD", 42, 2, 2},
    {"sgprStridesC", 44, 2, 2}, {"sgprGSU", 46, 1, 1},
};
inline constexpr pin late_scalar[]={
    {"sgprSrdA", 48, 4, 4}, {"sgprSrdB", 52, 4, 4}, {"sgprShadowLimitA", 56, 2, 2},
    {"sgprShadowLimitB", 58, 2, 2}, {"sgprStaggerUIter", 47, 1, 1}, {"sgprWrapUA", 60, 2, 2},
    {"sgprWrapUB", 62, 2, 2}, {"sgprGlobalReadIncsA", 64, 1, 1}, {"sgprGlobalReadIncsB", 65, 1, 1},
};
inline constexpr pin scalar_offsets[]{
    {"sgprScalarGlobalReadOffsetA", 66, 3, 1}, {"sgprScalarGlobalReadOffsetB", 69, 3, 1},
};
inline constexpr pin early_vector[]={
    {"vgprBase", 6, 20, 1}, {"vgprLocalWriteAddrA", 2, 1, 1}, {"vgprLocalWriteAddrB", 3, 1, 1},
    {"vgprGlobalReadOffsetA", 0, 1, 1}, {"vgprGlobalReadOffsetB", 1, 1, 1},
    {"vgprLocalReadAddrA", 4, 1, 1}, {"vgprLocalReadAddrB", 5, 1, 1}, {"vgprSerial", 26, 1, 1},
};

inline c::register_allocation reference_assignments(std::span<const pin> vectors,
    std::span<const pin> read_offsets) {
    std::vector<c::register_role> roles;
    auto put=[&](auto&& pins, c::register_bank bank) {
        for (const auto& pin : pins)
            roles.push_back({pin.name, bank, pin.width, pin.alignment, {0, 1}, pin.first});
    };
    put(early_scalar, c::register_bank::sgpr);
    put(late_scalar, c::register_bank::sgpr);
    put(read_offsets, c::register_bank::sgpr);
    put(vectors, c::register_bank::vgpr);
    return c::allocate_registers(roles, {102, 128, 16});
}

inline c::kernel_assembly entry_aliases(const c::register_allocation& allocated, std::span<const pin> vectors,
    std::string_view symbol, const c::kernel_configuration& config, std::array<unsigned, 2> load_widths) {
    using c::reference_alias;
    using c::reference_banner;
    using c::reference_blank;
    using c::reference_comment;
    using c::reference_integer;
    using c::register_name;
    using c::register_offset;
    c::kernel_assembly file{{
        c::reference_label{symbol, {}}, c::reference_label{"label_ASM_Start", "Main body of the asm kernel"},
        reference_blank{}, reference_banner{"VGPR Assignments for MX"},
        reference_alias{"vgprMXSBase", reference_integer{0}},
        reference_blank{}, reference_banner{"VGPR Macro Assignments for MX"},
        reference_blank{}, reference_banner{"VGPR Assignments"},
        reference_comment{"ValuC range: [0-0), serializedStore enabled"},
        reference_alias{"vgprValuC", reference_integer{0}},
        reference_comment{"ValuA/B   Xn=PLR buffer idx,  In=InnerUnroll idx"},
    }};
    auto& out=file.sections;
    const auto name=[&](std::string_view id) { return register_name{id, allocated.reg(id)}; };
    const auto printed_base=[&](std::string_view id, register_name base, unsigned offset, unsigned width) {
        out.emplace_back(std::in_place_type<reference_alias>, id, register_offset{base, offset});
        const auto first=base.range.part(offset).first;
        return register_name{id, c::register_operand{.bank=base.range.bank, .first=first, .width=width}};
    };
    for (const auto& binding:vectors) out.emplace_back(std::in_place_type<reference_alias>, binding.name, allocated.reg(binding.name));
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_banner{"VGPR Macro Assignments"});
    const auto vgpr=name("vgprBase");
    const auto valu_a=printed_base("vgprValuA_X0_I0_BASE", vgpr, 0, 4);
    const auto valu_b=printed_base("vgprValuB_X0_I0_BASE", vgpr, 4, 4);
    const auto pack_b=printed_base("vgprValuB_X0_I0_D0_PACK", vgpr, 8, 4);
    const auto g2la=printed_base("vgprG2LA_BASE", vgpr, 12, load_widths[0]);
    const auto g2lb=printed_base("vgprG2LB_BASE", vgpr, 12+load_widths[0], load_widths[1]);
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuA_X0_I0", register_offset{valu_a, 0});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuA_X1_I0", register_offset{valu_a, 2});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuB_X0_I0", register_offset{valu_b, 0});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuB_X1_I0", register_offset{valu_b, 2});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuB_X0_I0_D1", register_offset{pack_b, 0});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprValuB_X1_I0_D1", register_offset{pack_b, 2});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprG2LA", register_offset{g2la, 0});
    out.emplace_back(std::in_place_type<reference_alias>, "vgprG2LB", register_offset{g2lb, 0});
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_banner{"SGPR Assignments"});
    for (const auto& binding:early_scalar) out.emplace_back(std::in_place_type<reference_alias>, binding.name, allocated.reg(binding.name));
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_comment{"Size Assignments"});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprSizeI", register_offset{name("sgprSizesFree"), 0});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprSizeJ", register_offset{name("sgprSizesFree"), 1});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprSizeK", register_offset{name("sgprSizesFree"), 2});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprSizeL", register_offset{name("sgprSizesSum"), 0});
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_comment{"Stride Assignments"});
    out.emplace_back(std::in_place_type<reference_alias>, "constStrideD0I", reference_integer{1});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideD1J", register_offset{name("sgprStridesD"), 0});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideDK", register_offset{name("sgprStridesD"), 1});
    out.emplace_back(std::in_place_type<reference_alias>, "constStrideC0I", reference_integer{1});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideC1J", register_offset{name("sgprStridesC"), 0});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideCK", register_offset{name("sgprStridesC"), 1});
    out.emplace_back(std::in_place_type<reference_alias>, "constStrideAL", reference_integer{1});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideA0I", register_offset{name("sgprStridesA"), 0});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideAK", register_offset{name("sgprStridesA"), 1});
    out.emplace_back(std::in_place_type<reference_alias>, "constStrideB1J", reference_integer{1});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideBL", register_offset{name("sgprStridesB"), 0});
    out.emplace_back(std::in_place_type<reference_alias>, "sgprStrideBK", register_offset{name("sgprStridesB"), 1});
    out.emplace_back(reference_blank{});
    out.emplace_back(std::in_place_type<reference_alias>, "MT0", reference_integer{config.tile[0]});
    out.emplace_back(std::in_place_type<reference_alias>, "MT1", reference_integer{config.tile[1]});
    out.emplace_back(std::in_place_type<reference_alias>, "DepthU", reference_integer{config.depth_u});
    out.emplace_back(reference_comment{"Number of elements to shift-left SRD"});
    out.emplace_back(std::in_place_type<reference_alias>, "SrdShiftLeftA", reference_integer{config.global_read_width[0]});
    out.emplace_back(std::in_place_type<reference_alias>, "SrdShiftLeftB", reference_integer{config.global_read_width[1]});
    out.emplace_back(reference_comment{"2GB limit - set offsets to -1 to exceed this and clamp"});
    out.emplace_back(std::in_place_type<reference_alias>, "BufferLimit", reference_integer{0xffffffff, c::integer_style::hexadecimal});
    out.emplace_back(std::in_place_type<reference_alias>, "BufferOOB", reference_integer{0xfffff000, c::integer_style::hexadecimal});
    out.emplace_back(reference_blank{});
    constexpr unsigned data_format=4;
    out.emplace_back(c::reference_srd_upper_word{data_format<<15});
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_comment{"Global Offset A"});
    out.emplace_back(reference_blank{});
    out.emplace_back(reference_comment{"Global Offset B"});
    out.emplace_back(reference_blank{});
    return file;
}

inline c::kernel_assembly alpha_guard(const c::register_allocation& allocated) {
    const c::register_name alpha{"sgprAlpha", allocated.reg("sgprAlpha")};
    const c::register_name length{"sgprSizesSum", allocated.reg("sgprSizesSum")};
    constexpr std::string_view nonzero="label_AlphaNonZero";
    const c::symbolic_register named_alpha{{alpha, 0}};
    const c::symbolic_register named_length{{length, 0}, true};
    return c::kernel_assembly{{
        c::reference_comment{"Short circuit condition if Alpha == 0, then sumDims=0"},
        c::reference_instructions{
            c::emit_alpha_zero_guard(alpha.range, length.range, nonzero, c::wavefront_size::wave64),
            {{{{}, named_alpha, {}}, "s[Alpha] == 0.0f ?"}, {{}, "branch if s[Alpha] != 0"},
             {{named_length, {}}, "Set summation dim=0 if Alpha == 0"}, {}}
        },
    }};
}

} // namespace k0_reference_layout_detail

inline k0_reference_layout_data reference_layout(std::string_view symbol, const codegen::kernel_configuration& config,
    std::span<const k0_reference_layout_detail::pin> vectors,
    std::span<const k0_reference_layout_detail::pin> read_offsets={},
    std::array<unsigned, 2> load_widths={4, 4}, codegen::amdgpu_target target=codegen::gfx950_target) {
    using namespace k0_reference_layout_detail;
    const auto allocation=reference_assignments(vectors, read_offsets);
    c::kernel_assembly late;
    const auto append_aliases=[&](std::span<const pin> pins) {
        for (const auto& binding:pins)
            late.sections.emplace_back(std::in_place_type<c::reference_alias>, binding.name, allocation.reg(binding.name));
    };
    append_aliases(late_scalar);
    append_aliases(read_offsets);
    c::instruction_sequence end;
    end.label("label_KernelEnd");
    end.emit("s_endpgm");
    return {
        {{c::reference_heading{target, symbol}}},
        {{c::reference_config{config.registers, {4, 1}, {config.tile[0]/4, config.tile[1]}, {1, 1},
            config.global_read_width, {false, false}, config.scalar_global_read_offsets}}},
        entry_aliases(allocation, vectors, symbol, config, load_widths),
        std::move(late),
        alpha_guard(allocation),
        {{c::reference_blank{}, c::reference_banner{"Begin setupNewTile"}, c::reference_blank{}}},
        {{c::reference_banner{"End setupNewTile"}}},
        {{c::reference_instructions{std::move(end), {{}, {{}, "Kernel End"}}},
          c::reference_label{"label_ASM_End", "The end of the kernel"}}},
    };
}

inline k0_reference_layout_data k0_reference_layout(const codegen::kernel_configuration& config=ordinary_gfx950,
    std::string_view symbol=k0_reference_symbol, codegen::amdgpu_target target=codegen::gfx950_target) {
    using namespace k0_reference_layout_detail;
    const auto geometry=resolve_k0_reduction_geometry(config);
    auto vectors=std::to_array(early_vector);
    vectors.front().width=geometry.serial().first-vectors.front().first;
    vectors.back().first=geometry.serial().first;
    auto offsets=std::to_array(scalar_offsets);
    offsets[0].width=geometry.loads[0]-1;
    offsets[1].first=offsets[0].first+offsets[0].width;
    offsets[1].width=geometry.loads[1]-1;
    return reference_layout(symbol, config, vectors, offsets, geometry.loads, target);
}

} // namespace tensilelite::app
