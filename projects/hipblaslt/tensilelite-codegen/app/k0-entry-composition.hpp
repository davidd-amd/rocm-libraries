// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reference-assembly.hpp"

namespace tensilelite::codegen::k0 {

inline void write_route_join_assignments(std::ostream& out) {
    render_reference_sections(out,tile_assignments());
}

inline void write_tile_setup_begin(std::ostream& out) {
    out<<'\n';
    render_reference_banner(out,"Begin setupNewTile");
    out<<'\n';
}

}
