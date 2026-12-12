// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-remap.hpp"
#include "k0-output-setup.hpp"
#include "k1-configuration.hpp"
#include "k1-grouped.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr StoreRemapGeometry geometry{app::k1_configuration.macro_tile[0],app::k1_configuration.max_workgroup_size,4,2};
static_assert((geometry.validate(),geometry.pitch()==20));
static_assert(geometry.lds_read_step_bytes()==640 && geometry.lds_bias_base()==1280);
inline constexpr StoreCoordinateInputs coordinate_inputs{{v(27),"vgprSerial"},
    {s(2),"sgprWorkGroup0"},{s(3),"sgprWorkGroup1"},
    {s(44),"sgprStrideC1J"},{s(42),"sgprStrideD1J"},app::k1_configuration.macro_tile};
inline constexpr StoreCoordinateRegisters coordinate_regs{
    {v(0),v(1)},{v(2),v(3)},v(4),v(5),s(8)};
inline constexpr StoreRemapRegisters remap{v(4),v(5),v(6),v(7),v(8),
    v(9),v(10),v(11),v(12),v(13),s(12),s(13)};
inline constexpr RemappedOutputRegisters output{v(28,4),v(32,4),v(36,4),v(14),
    v(20),v(9),v(10,4),v(21)};
inline constexpr BatchReadBinding log2_bytes{s(9),"sgprGSULog2BpeD"};
inline constexpr auto epilogue=k0::output_epilogue_registers;
inline constexpr OutputVariantInputs output_inputs{{s(16,4),"sgprSrdD"},coordinate_inputs.stride_d,
    coordinate_inputs.tile_x,{v(0,32),"vgprValuC"},
    {epilogue.activation_type,epilogue.activation_alpha,epilogue.activation_beta},
    geometry.tile,0,geometry.lds_scale_offset()};
inline constexpr auto ordinary_argument_fields=k0::output_argument_fields(app::k1_configuration.launch_layout);
inline constexpr auto external_argument_fields=k0::output_argument_fields(external_layout);
inline constexpr OutputSetupInputs setup_inputs{
    {{s(0,2),"sgprKernArgAddress"},{s(5),"sgprArgType"},{s(46),"sgprGSU"},
     ordinary_argument_fields,external_argument_fields,app::k1_configuration.launch_layout.slots[4].offset,
     k0_gsu_encoding},
    coordinate_inputs,{{s(4),"sgprWorkGroup2"},{s(24),"sgprSizeI"},0x20000,36,"Srd127_96",
                        0,geometry.lds_scale_offset(),geometry.wavefront,geometry.lds_bias_base(),false}};
inline constexpr OutputSetupRegisters staging{epilogue,
    {{},{},v(14),v(15),s(8)},s(8),v(16),v(17),v(9)};
inline constexpr OutputSetupNames names{"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
    "label_LoadExternalEpilogueStructEnd","","label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End",{}};
inline constexpr std::array<std::string_view,4> released_reduction{
    "sgprLoopCounterL","sgprOrigLoopCounter","sgprSrdA","sgprSrdB"};
inline constexpr OutputSetupNames ordinary_names{"label_Summation_End_7","label_LoadExternalEpilogueStruct_1",
    "label_LoadExternalEpilogueStructEnd_1","label_GSU_4","label_Load_Biasf32_0_1","label_Load_Biasf16_0_1",
    "label_Load_Bias_End_1",released_reduction};
inline constexpr OptimizedOutputLabels labels{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB",
    "label_GW_B0_FD0_VW4_OptNLL_MB_Then","label_GW_End",{epilogue.address_scale.alias,epilogue.srd_scale.alias}};
inline constexpr BatchReadBinding packed_alpha{s(36,2),"sgprAlpha"};
inline constexpr RemappedOutputBeta ordinary_beta{{s(37),"sgprBeta"},{s(20,4),"sgprSrdC"},v(32,4),v(19)};
inline constexpr RemappedOutputRegisters beta_output{output.values,v(36,4),v(40,4),output.activation_temp,
    output.bias_address,output.shared_address,output.read_values,output.store_address};
inline constexpr OrdinaryRemappedOutputLabels ordinary_beta_zero_labels{"label_GW_B0_FD0_VW4_GSU1_NonEdge",
    "_6","label_GW_End_2","label_GW_B0_FD0_VW4_GSU1_NonEdgeEnd"};
inline constexpr OrdinaryRemappedOutputLabels ordinary_beta_active_labels{"label_GW_B1_FD0_VW4_GSU1_NonEdge",
    "_Beta_2","label_GW_End_2","label_GW_B1_FD0_VW4_GSU1_NonEdgeEnd"};
inline constexpr std::array output_store_axes{
    WorkspaceStoreAxis{setup_inputs.staging.extent_m,{s(14),"sgprNumWorkGroups0"},
        coordinate_inputs.tile_x,app::k1_configuration.macro_tile[0]},
    WorkspaceStoreAxis{{s(25),"sgprSizeJ"},{s(15),"sgprNumWorkGroups1"},
        coordinate_inputs.tile_y,app::k1_configuration.macro_tile[1]}};
inline constexpr std::array workspace_axes{
    WorkspaceStoreAxis{setup_inputs.staging.extent_m,{s(14),"sgprNumWorkGroups0"},coordinate_inputs.tile_x,geometry.tile},
    WorkspaceStoreAxis{{s(25),"sgprSizeJ"},{s(15),"sgprNumWorkGroups1"},coordinate_inputs.tile_y,geometry.tile}};
inline constexpr MaskedRemappedStore workspace_edge{{workspace_axes[0].extent,workspace_axes[1].extent},
    {v(14),v(15)},{s(58,2),s(60,2)},v(9),output.read_values};
inline constexpr RemappedOutputRegisters workspace_output{v(20,4),{},{},{},{},v(9),output.read_values,v(18)};

inline std::vector<ReferenceAlias> output_aliases() {
    std::vector<ReferenceAlias> aliases{
        {"vgprValuC",v(0,32)},{"sgprSrdD",s(16,4)},{"sgprKernArgAddress",s(0,2)},
        {"sgprArgType",s(5)},{"MT1",std::int64_t{16}},{"UNDEF",std::int64_t{0}},
        {"Srd127_96",std::int64_t{0x20000}},{"BufferOOB",std::int64_t{0xfffff000}}};
    for(const auto b:{coordinate_inputs.serial,coordinate_inputs.stride_c,coordinate_inputs.stride_d,
        coordinate_inputs.tile_x,coordinate_inputs.tile_y,log2_bytes,setup_inputs.staging.batch,
        setup_inputs.staging.extent_m,setup_inputs.arguments.packed_gsu,packed_alpha,
        ordinary_beta.beta,ordinary_beta.descriptor_c,workspace_axes[0].tile_count,
        workspace_axes[1].tile_count,workspace_axes[1].extent})
        aliases.push_back({std::string(b.alias),b.reg});
    const auto extra=output_epilogue_aliases(epilogue);
    aliases.insert(aliases.end(),extra.begin(),extra.end());
    aliases.push_back({"sgprSizesFree",s(24,3)});
    for(const auto& axis:output_store_axes)
        for(const auto binding:{axis.extent,axis.tile_count})
            if(binding.alias!=setup_inputs.staging.extent_m.alias)
                aliases.push_back({std::string(binding.alias),binding.reg});
    return aliases;
}

inline void write_optimized_output(std::ostream& out) {
    const auto aliases=output_aliases();
    const auto coordinates=emit_single_wave_store_coordinates(coordinate_inputs,coordinate_regs,geometry,"");
    const auto addresses=emit_single_wave_remap(coordinate_inputs,remap,log2_bytes,geometry);
    const auto render=[&](const ReferenceProgram& program) {
        render_reference_program(out,program,aliases);
    };
    render(emit_output_arguments(setup_inputs,staging,names,OutputSetupRoute::OptimizedNoLoad,{false,26}));
    render(coordinates.instructions);
    render(addresses);
    render(emit_output_scale_and_bias(setup_inputs,staging,names,OutputSetupRoute::OptimizedNoLoad));
    render(emit_optimized_remapped_output(output_inputs,{0,4},coordinates,remap,output,labels,geometry));
}

inline void write_ordinary_output_arguments(std::ostream& out) {
    render_reference_program(out,emit_output_arguments(setup_inputs,staging,ordinary_names,
        OutputSetupRoute::Ordinary,{false}),output_aliases());
}

inline void write_ordinary_output_dispatch(std::ostream& out,bool beta_active) {
    const std::string route=beta_active?"GW_B1":"GW_B0";
    ReferenceProgram dispatch;
    dispatch.label("label_"+route+"_GSU1",{.before=beta_active?"":"\n"});
    dispatch.label("label_"+route+"_FD0_GSU1");
    const auto edge="label_"+route+"_FD0_VW4_GSU1";
    emit_workspace_store_edge_check(dispatch,output_store_axes[0],s(28,2),0,edge+"_Else");
    emit_workspace_store_edge_check(dispatch,output_store_axes[1],s(28,2),1,edge+"_Then");
    render_reference_program(out,dispatch,output_aliases());
}

inline void write_ordinary_output_setup(std::ostream& out) {
    out<<"label_GSU_5:\n";
    const auto aliases=output_aliases();
    render_reference_program(out,emit_output_scale_and_bias(setup_inputs,staging,ordinary_names,
        OutputSetupRoute::Ordinary),aliases);
    ReferenceProgram beta;
    emit_batch_read_instruction(beta,"s_cmpk_eq_u32",{ordinary_beta.beta.full(),0},"// Beta == 0");
    emit_batch_read_instruction(beta,"s_cbranch_scc0",{BatchReadOperand{"label_GW_B1_GSU1"}},
        "// Branch if Beta is not zero");
    render_reference_program(out,beta,aliases);
    write_ordinary_output_dispatch(out,false);
}

inline void write_ordinary_remap_coordinates(std::ostream& out) {
    const auto aliases=output_aliases();
    render_reference_program(out,emit_single_wave_store_coordinates(coordinate_inputs,coordinate_regs,geometry,
        "/* not-LocalSplitU: global write indices */\n").instructions,aliases);
    render_reference_program(out,emit_single_wave_remap(coordinate_inputs,remap,log2_bytes,geometry),aliases);
}

inline void write_ordinary_full_beta_zero(std::ostream& out) {
    const auto coordinates=emit_single_wave_store_coordinates(coordinate_inputs,coordinate_regs,geometry,"");
    render_reference_program(out,emit_ordinary_full_remapped_output(output_inputs,{0,4},coordinates,remap,output,
        ordinary_beta_zero_labels,geometry,packed_alpha),output_aliases());
}

inline void write_ordinary_full_beta_active(std::ostream& out) {
    const auto coordinates=emit_single_wave_store_coordinates(coordinate_inputs,coordinate_regs,geometry,"");
    render_reference_program(out,emit_ordinary_full_remapped_output(output_inputs,{0,4},coordinates,remap,beta_output,
        ordinary_beta_active_labels,geometry,packed_alpha,ordinary_beta),output_aliases());
}

inline void write_remapped_workspace(std::ostream& dst) {
    using Op=BatchReadOperand;
    ReferenceProgram out;
    constexpr std::string_view partial_end="label_GW_End_1";
    constexpr std::string_view kernel_end="label_KernelEnd";
    constexpr std::string_view final_output="label_GSU_5";
    constexpr std::string_view edge_m="label_GW_B0_FD0_VW4_MB_Else";
    constexpr std::string_view edge_n="label_GW_B0_FD0_VW4_MB_Then";
    constexpr Reg edge_scratch=s(28,2);
    const StoreCoordinates coordinates{{},coordinate_regs.coordinates,coordinate_regs.row_offsets};
    emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt(0)"}},"// wait for 36 bytes of kern args.",
        "/* not-LocalSplitU: global write */\n\n"+reference_banner("Global Write Elements"));
    emit_batch_read_instruction(out,"s_and_b32",{s(8),setup_inputs.arguments.packed_gsu.full(),
        Op{k0_gsu_encoding.count_mask,HexImmediate{}}},"// Restore GSU");
    emit_batch_read_instruction(out,"s_cmp_eq_u32",{s(8),1},"// GSU == 1 ?");
    emit_batch_read_instruction(out,"s_cbranch_scc0",{Op{"label_NoBranch_8"}},"// Only branch on scc1");
    emit_workspace_long_branch(out,s(58,2),s(60),final_output,"// long branch if GSU == 1\n");
    out.label("label_NoBranch_8");
    out.label("label_GW_B0_MB",{.before=".set sgprAddressScaleAlphaVec, UNDEF\n.set sgprSrdScaleAlphaVec, UNDEF\n"});
    out.label("label_GW_B0_FD0_MB");
    emit_workspace_store_edge_check(out,workspace_axes[0],edge_scratch,0,edge_m);
    emit_workspace_store_edge_check(out,workspace_axes[1],edge_scratch,1,edge_n);
    const auto batch=[&](const MaskedRemappedStore* masked,std::span<const Reg> values,Reg addresses) {
        emit_remapped_workspace_batch(out,output_inputs,coordinates,remap,workspace_output,masked,{0,4},
            geometry,v(16),values,addresses);
        emit_batch_read_instruction(out,"s_branch",{Op{partial_end}},"// jump to end");
    };
    out.label("label_GW_B0_FD0_VW4_MB_NonEdge");
    const std::array vector_values{workspace_output.values};
    batch(nullptr,vector_values,{});
    out.label("label_GW_B0_FD0_VW4_MB_NonEdgeEnd");
    out.label(std::string(edge_n));
    batch(&workspace_edge,vector_values,v(9));
    out.label(std::string(edge_m));
    out.label("label_GW_B0_FD0_VW1_MB_Else");
    out.label("label_GW_B0_FD0_VW1_MB_Then");
    const std::array scalar_values{v(9),v(17),v(18),v(19)};
    batch(&workspace_edge,scalar_values,v(20,4));
    out.label(std::string(partial_end));
    emit_workspace_long_branch(out,edge_scratch,s(30),kernel_end);
    render_reference_program(dst,out,output_aliases());
}

}
