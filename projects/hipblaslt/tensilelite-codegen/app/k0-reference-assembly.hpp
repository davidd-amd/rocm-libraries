// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../entry.hpp"
#include "gfx950-gemm-reference-entry.hpp"
#include "k0-entry.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr ReferenceConfig reference_config{27,4,76,4,1,8,32,1,1,1,1,false,false,true};

inline std::vector<ReferenceSection> entry_assignments(const kernel::configuration& config=app::k0_configuration) {
    return gfx950_gemm_entry_assignments(config,{v(2),v(3),v(0),v(1),v(4),v(5),entry_registers.serial,1,1});
}

inline std::vector<ReferenceSection> tile_assignments() {
    auto aliases=gfx950_gemm_tile_aliases();
    aliases.push_back({"sgprScalarGlobalReadOffsetA",s(66,3)});
    aliases.push_back({"sgprScalarGlobalReadOffsetB",s(69,3)});
    return {{"",std::move(aliases),{}}};
}

inline std::vector<ReferenceAlias> entry_aliases() {
    std::vector<ReferenceAlias> aliases;
    for(const auto& section:entry_assignments())
        aliases.insert(aliases.end(),section.aliases.begin(),section.aliases.end());
    return aliases;
}

inline ReferenceProgram alpha_guard_reference(Reg alpha, Reg reduction_length,
                                              std::string_view alpha_nonzero_label,
                                              WavefrontSize wave_size) {
    ReferenceProgram guard;
    guard.instructions=emit_alpha_zero_guard(alpha,reduction_length,alpha_nonzero_label,wave_size);
    guard.formats={
        {.before="/* Short circuit condition if Alpha == 0, then sumDims=0 */\n",
         .comment="// s[Alpha] == 0.0f ?",
         .operands={std::monostate{},ReferenceRegister{"sgprAlpha"}}},
        {.comment="// branch if s[Alpha] != 0"},
        {.comment="// Set summation dim=0 if Alpha == 0",
         .operands={ReferenceRegister{"sgprSizesSum",0,true}}},
        {}
    };
    return guard;
}

inline ReferenceProgram end_kernel_reference() {
    ReferenceProgram program;
    program.label("label_KernelEnd");
    program.emit("s_endpgm",{}, {.comment="// Kernel End"});
    program.label("label_ASM_End",{.comment="/// The end of the kernel",.comment_column=16});
    return program;
}

}
