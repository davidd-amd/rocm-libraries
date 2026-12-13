// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-tile-count.hpp"

#include <cassert>
#include <stdexcept>

namespace cg = tensilelite::codegen;

int main() {
    const auto k0 = cg::lower_llvm_tile_count(32, 12, 27);
    assert(k0.opcode == "s_lshr_b32" && k0.shift == 5);

    const auto different_depth_and_registers = cg::lower_llvm_tile_count(64, 5, 33);
    assert(different_depth_and_registers.opcode == "s_lshr_b32" &&
           different_depth_and_registers.shift == 6);

    const auto same_register = cg::lower_llvm_tile_count(16, 27, 27);
    assert(same_register.opcode == "s_lshr_b32" && same_register.shift == 4);

    for (const unsigned invalid_depth : {0u, 1u, 3u, 48u}) {
        try {
            static_cast<void>(cg::lower_llvm_tile_count(invalid_depth, 12, 27));
            assert(false);
        } catch (const std::invalid_argument&) {
        }
    }
}
