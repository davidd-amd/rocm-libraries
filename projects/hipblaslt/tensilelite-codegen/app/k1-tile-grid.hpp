// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../batch-prepad.hpp"
#include "k0-entry-composition.hpp"
#include "k0-gsu.hpp"
#include "k1-launch-setup.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr std::array read_prepad_bytes{
    app::k1_lds_geometry.element_bytes*app::k1_lds_geometry.tensor[0].wave_load->vector_width,
    app::k1_lds_geometry.element_bytes*app::k1_lds_geometry.tensor[1].wave_load->vector_width};

struct TileGridSetup {
    SplitCoordinates split;
    MappedTile tile;
    std::vector<ReferenceAlias> aliases;
};

inline TileGridSetup write_tile_grid_setup(std::ostream& out,const EntryPreamble& entry,
                                         const RawGrid& grid,const RoutedArguments& arguments) {
    auto aliases=gfx950_gemm_tile_aliases();
    render_reference_aliases(out,aliases);
    aliases.insert(aliases.end(),entry.aliases.begin(),entry.aliases.end());
    const auto prepad=emit_batch_address_prepad(arguments,entry.bindings.argument_type,s(16),read_prepad_bytes,
        {"sgprArgType","sgprAddressA","sgprAddressB","label_Skip_Address_Prepad_For_Pointer_Array"});
    const auto alpha=k0::alpha_guard_reference(arguments.fields.alpha,arguments.fields.k,
                                              "label_AlphaNonZero",WavefrontSize::wave64);
    render_reference_program(out,prepad,aliases);
    render_reference_program(out,alpha,aliases);
    k0::write_tile_setup_begin(out);
    auto split=k0::normalize_split_y(grid,entry.bindings);
    auto tile=k0::map_workgroup(grid,split.normalized_y,entry.bindings);
    tile.instructions.trailer.clear();
    render_reference_program(out,split.instructions,aliases);
    render_reference_program(out,tile.instructions,aliases);
    return {std::move(split),std::move(tile),std::move(aliases)};
}

}
