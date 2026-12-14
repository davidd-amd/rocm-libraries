// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "app/k0-composition.hpp"
#include "app/k0-descriptor.hpp"
#include "app/k0-output-composition.hpp"

#include <filesystem>
#include <fstream>

namespace tensilelite::test::ordinary_output {

namespace c=tensilelite::codegen;
namespace app=tensilelite::app;
namespace fs=std::filesystem;

inline constexpr auto narrow_output_config=[] {
    auto config=app::ordinary_gfx950;
    config.tile={32, 16};
    config.wave_group={2, 1};
    config.workgroup={16, 8, 1};
    return config;
}();

struct fixture {
    c::kernel_entry entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
    c::routed_arguments route=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
    c::batch_address_inputs batch=app::k0_batch_inputs(entry.bindings);
    c::batch_address_registers batch_registers=app::resolve_k0_batch_registers();
    std::array<c::register_name, 2> tiles=app::k0_reduction_index_registers().tile_count;
    app::k0_split_traversal traversal=app::emit_k0_split_traversal(entry.bindings, route,
        c::raw_grid{{}, batch.mapped_x, batch.mapped_y, batch.batch_index},
        tiles[0], tiles[1], batch_registers, app::allocate_k0_reduction_accumulators());
    app::k0_output_setup setup=app::emit_k0_output_setup(entry.bindings, route, traversal, batch);

    std::string compose(const c::output_setup& ordinary, const c::output_staging& staging) const {
        const auto free_sizes=app::k0_reduction_index_inputs(entry.bindings).free_sizes;
        const auto workspace=app::emit_k0_workspace(traversal, route, batch, tiles[0], tiles[1], free_sizes, ordinary.lanes);
        return c::render_reference_assembly(ordinary.instructions)
            +c::render_reference_assembly(workspace.stores)
            +c::render_reference_assembly(staging.instructions);
    }

    std::string probe(std::string_view symbol, std::string_view body) const {
        auto aliases=app::k0_batch_aliases(route, batch, batch_registers);
        const auto bind=[&](c::register_name alias) {
            aliases.sections.emplace_back(c::reference_alias{alias.name, alias.range});
        };
        for (const auto& role:{entry.bindings.serial, tiles[0], tiles[1], app::k0_beta_zero_registers.value_alias,
                setup.ordinary.epilogue.scale_srd, setup.ordinary.epilogue.bias_srd})
            bind(role);
        for (const auto& role:setup.ordinary.epilogue.arguments()) bind(role);
        const auto inputs=app::k0_output_variant_inputs(route, traversal, setup);
        bind(inputs.alpha_pair);
        bind(inputs.beta);

        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases) << body
            << "label_KernelEnd:\ns_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        return std::move(source).str();
    }
};

inline void save(const fs::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

inline void save_owned(const fs::path& output, std::string_view assembly) {
    if (!fs::create_directory(output)) throw std::runtime_error("output already exists");
    save(output/"1.s", assembly);
}

} // namespace tensilelite::test::ordinary_output
