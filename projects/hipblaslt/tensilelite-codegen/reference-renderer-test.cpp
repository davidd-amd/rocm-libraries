// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "reference-assembly.hpp"

#include <cassert>
#include <utility>

namespace c = tensilelite::codegen;

int main() {
    auto move_immediate = [](c::Reg destination, std::string_view name,
                             c::IntegerStyle format, std::string_view comment) {
        c::Sequence body;
        body.emit("s_mov_b32", {destination, std::int64_t{16}});
        const c::SymbolicRegister spelling{{{name, destination}, 0}};
        return c::ReferenceInstructions{std::move(body), {{{spelling, format}, comment}}};
    };

    // These blocks stand in for the descriptor and metadata owned by TL-04b.
    c::KernelAssembly model{{
        c::ReferenceDeclarations{".amdhsa_kernel example\n.end_amdhsa_kernel\n"},
        c::ReferenceDeclarations{".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"},
        c::ReferenceLabel{"example", "Entry"},
        c::ReferenceAlias{"sgprMask", c::s(4)},
        move_immediate(c::s(4), "sgprMask", c::IntegerStyle::hexadecimal, "Mask"),
    }};
    const c::ReferenceRenderStyle style{32};
    assert(c::render_reference_assembly(model, style) ==
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           "example:  /// Entry\n"
           ".set sgprMask, 4\n"
           "s_mov_b32 s[sgprMask], 0x10     // Mask\n");

    // Change the order and pass a different spelling, register, format and comment.
    std::swap(model.sections[0], model.sections[1]);
    model.sections[3].emplace<c::ReferenceAlias>("sgprLimit", c::s(7));
    model.sections[4] = move_immediate(c::s(7), "sgprLimit", c::IntegerStyle::decimal, "Limit");
    assert(c::render_reference_assembly(model, style) ==
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           "example:  /// Entry\n"
           ".set sgprLimit, 7\n"
           "s_mov_b32 s[sgprLimit], 16      // Limit\n");

    // A symbolic operand is permitted only when it names the numeric register.
    auto& node = std::get<c::ReferenceInstructions>(model.sections.back()).styles[0];
    node.operands[0] = c::SymbolicRegister{{{"sgprLimit", c::s(8)}, 0}};
    bool rejected = false;
    try {
        (void)c::render_reference_assembly(model);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}
