// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "reference-assembly.hpp"

#include <catch2/catch_test_macros.hpp>
#include <utility>

namespace c = tensilelite::codegen;

TEST_CASE("Reference assembly keeps declaration order and operand spelling") {
    auto move_immediate = [](c::register_operand destination, std::string_view name,
                             c::integer_style format, std::string_view comment) {
        c::instruction_sequence body;
        body.emit("s_mov_b32", {destination, std::int64_t{16}});
        const c::symbolic_register spelling{{{name, destination}, 0}};
        return c::reference_instructions{std::move(body), {{{spelling, format}, comment}}};
    };

    // These blocks stand in for the descriptor and metadata owned by TL-04b.
    c::kernel_assembly model{{
        c::reference_declarations{".amdhsa_kernel example\n.end_amdhsa_kernel\n"},
        c::reference_declarations{".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"},
        c::reference_label{"example", "Entry"},
        c::reference_alias{"sgprMask", c::make_scalar_register_operand(c::register_index{4})},
        move_immediate(c::make_scalar_register_operand(c::register_index{4}), "sgprMask", c::integer_style::hexadecimal, "Mask"),
    }};
    const c::reference_render_style style{32};
    REQUIRE(c::render_reference_assembly(model, style) ==
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           "example:  /// Entry\n"
           ".set sgprMask, 4\n"
           "s_mov_b32 s[sgprMask], 0x10     // Mask\n");

    // Change the order and pass a different spelling, register, format and comment.
    std::swap(model.sections[0], model.sections[1]);
    model.sections[3].emplace<c::reference_alias>("sgprLimit", c::make_scalar_register_operand(c::register_index{7}));
    model.sections[4] = move_immediate(c::make_scalar_register_operand(c::register_index{7}), "sgprLimit", c::integer_style::decimal, "Limit");
    REQUIRE(c::render_reference_assembly(model, style) ==
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           "example:  /// Entry\n"
           ".set sgprLimit, 7\n"
           "s_mov_b32 s[sgprLimit], 16      // Limit\n");

    // A symbolic operand is permitted only when it names the numeric register.
    auto& node = std::get<c::reference_instructions>(model.sections.back()).styles[0];
    node.operands[0] = c::symbolic_register{{{"sgprLimit", c::make_scalar_register_operand(c::register_index{8})}, 0}};
    REQUIRE_THROWS_AS((void)c::render_reference_assembly(model), std::invalid_argument);
}
