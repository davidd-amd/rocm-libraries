// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped.hpp"
#include "app/k0-reference-assembly.hpp"

#include <iostream>

namespace cg=tensilelite::codegen;

int main() {
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    const auto names=cg::k0::grouped_names();
    const auto route=cg::k0::emit_grouped_route(entry.bindings);
    const auto& packed=route.packed_arguments;
    const auto& fields=packed.fields;
    const auto aliases=cg::k0::entry_aliases();

    // Use the pinned AMDGPU device-call ABI for this leaf and keep the call target out of the loaded fields.
    const auto return_pc=cg::s(30,2);
    const auto saved_return_pc=cg::s(72,2);
    const auto call_target=cg::s(74,2);
    const auto value=cg::v(0);
    const auto address_offset=cg::v(2);
    constexpr std::string_view helper="tensilelite_llvm_tile_count";

    std::cout<<".text\n"
             <<".globl tensilelite_hybrid_route\n"
             <<".type tensilelite_hybrid_route,@function\n"
             <<"tensilelite_hybrid_route:\n";
    cg::render_reference_aliases(std::cout,aliases);
    std::cout<<"tensilelite_grouped_begin:\n";
    cg::render_reference_program(std::cout,route.selected.instructions,aliases);
    cg::render_reference_program(std::cout,packed.instructions,aliases);
    std::cout<<"tensilelite_grouped_end:\n"
             <<names.external_load<<":\n"
             <<"s_endpgm\n"
             <<names.loaded<<":\n"
             <<"s_waitcnt lgkmcnt(0)\n"
             <<"tensilelite_join_begin:\n";
    cg::render_reference_program(std::cout,packed.join,aliases);
    std::cout<<"tensilelite_join_end:\n"
             <<"tensilelite_alpha_begin:\n";
    cg::render_reference_program(std::cout,
        cg::k0::alpha_guard_reference(fields.alpha,fields.k,"label_AlphaNonZero",cg::WavefrontSize::wave64),
        aliases);
    std::cout<<"tensilelite_alpha_end:\n";

    cg::ReferenceProgram call;
    call.emit("v_mov_b32",{value,fields.k});
    call.emit("s_mov_b64",{saved_return_pc,return_pc});
    call.emit("s_getpc_b64",{call_target});
    constexpr std::string_view handoff_pc=".Lhandoff_pc";
    const std::string displacement=std::string(helper)+"-"+std::string(handoff_pc);
    call.label(std::string(handoff_pc));
    call.emit("s_add_u32",{call_target.part(0),call_target.part(0),"("+displacement+") & 0xffffffff"});
    call.emit("s_addc_u32",{call_target.part(1),call_target.part(1),"(("+displacement+") >> 32) & 0xffffffff"});
    call.emit("s_swappc_b64",{return_pc,call_target});
    call.emit("s_mov_b64",{return_pc,saved_return_pc});
    call.emit("v_mov_b32",{address_offset,std::int64_t{0}});
    call.emit("global_store_dword",{address_offset,value,fields.d});
    call.emit("s_endpgm",{});
    cg::render_reference_program(std::cout,call,aliases);
    std::cout<<".size tensilelite_hybrid_route, .-tensilelite_hybrid_route\n";
    return std::cout.good() ? 0 : 1;
}
