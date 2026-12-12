// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"

#include "app/k0-reference-assembly.hpp"
#include "app/k1-edge-output.hpp"
#include "app/k1-edge-shift.hpp"
#include "app/k1-pre-main.hpp"
#include "app/k1-read-addresses.hpp"
#include "app/k1-reduction-tail.hpp"

namespace tensilelite::codegen {
namespace {

// Unshortened symbol from the pinned K1 writer request.
constexpr std::string_view k1_symbol=
    "Cijk_Alik_Bjlk_HSS_BH_Bias_GG_HA_S_SAV_UserArgs_MT16x16x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0"
    "_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM"
    "0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA4_GRVWB8_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_K1_LDSSI0_LDST"
    "I0_LBSPPA128_LBSPPB128_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV"
    "0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn"
    "1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS16_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PL"
    "R1_PKA1_RAP0_SGROB0_SIA3_SS0_SPO0_SRVW2_SSO0_SVW4_SK0_SKFTR0_SKFDPO0_SKWS0_SKXCCM0_SNLL0_SIP1_SGRO0_TD"
    "MI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TL"
    "DS1_TLDSM1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA1_WSGRB1_WS64"
    "_WG16_4_1_WGMXCC1";

}

KernelDescriptor write_k1_kernel(std::ostream& out,const kernel::configuration& config) {
    const auto entry=k1::write_entry_preamble(out,k1_symbol);
    const auto route=k0::emit_grouped_route(entry.bindings,config.macro_tile,k1::external_layout);
    const auto external=k0::emit_external_route(route.selected,route.packed_arguments,k1::external_layout);
    const auto launch=k1::make_launch_setup(entry,route.packed_arguments.fields,external);
    k1::write_ordinary_launch_setup(out,launch,entry);
    for(const auto* program:{&route.selected.instructions,&route.packed_arguments.instructions,&external.instructions})
        render_reference_program(out,*program,entry.aliases);
    k1::write_grouped_launch_setup(out,launch,entry,external);
    const auto tile=k1::write_tile_grid_setup(out,entry,launch.ordinary_grid,external);
    const auto reads=k1::make_read_address_setup(entry.bindings,tile,launch.ordinary_lds,external);
    k1::write_read_address_setup(out,reads,tile);
    k1::write_reduction_setup(out,tile.tile);

    auto tensors=k1::vector_tensors;
    for(unsigned side=0;side<tensors.size();++side) {
        tensors[side].descriptor.reg=reads.descriptors[side];
        tensors[side].vector_offsets.reg=reads.vector_offsets[side];
        tensors[side].local_write.reg=launch.ordinary_lds.write_addresses[side];
    }
    render_reference_program(out,emit_first_vector_prefetch(tensors,k1::main_inputs.loop_count,
        "label_ShadowInitStart"),tile.aliases);
    k1::write_pre_main(out,external,entry.bindings,tile.aliases);
    k1::write_main_reduction(out);
    k1::write_optimized_no_load(out);
    k1::write_optimized_output(out);
    k1::write_ordinary_no_load(out);
    k1::write_reduction_tail(out,k1::schedule.accumulators);

    k1::write_ordinary_output_arguments(out);
    render_reference_program(out,k1::emit_edge_accumulator_shift(k1::schedule.accumulators),tile.aliases);
    k1::write_ordinary_remap_coordinates(out);
    k1::write_remapped_workspace(out);
    k1::write_ordinary_output_setup(out);
    k1::write_ordinary_full_beta_zero(out);
    k1::write_ordinary_n_edge_beta_zero(out);
    k1::write_ordinary_m_edge_beta_zero(out);
    k1::write_ordinary_output_dispatch(out,true);
    k1::write_ordinary_full_beta_active(out);
    k1::write_ordinary_n_edge_beta_active(out);
    k1::write_ordinary_m_edge_beta_active(out);
    out<<"label_GW_End_2:\n";
    render_reference_program(out,k0::end_kernel_reference(),{});
    return k1::reference_declarations(k1_symbol,config).kernel;
}

}
