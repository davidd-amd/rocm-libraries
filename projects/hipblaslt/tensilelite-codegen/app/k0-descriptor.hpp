// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../descriptor.hpp"
#include "k0-entry.hpp"

namespace tensilelite::app {

// Captured request identity for this CPU fixture. The renderer accepts a symbol from its caller.
inline constexpr std::string_view k0_reference_symbol =
    "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_"
    "AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVS"
    "M0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_K1_LDSSI0_L"
    "DSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1"
    "_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NT"
    "WS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0"
    "_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SK0_SKFTR0_SKFDPO0_SKWS0_SKXCCM0_SNLL0_SIP"
    "1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_T"
    "HM0_THWS0_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSG"
    "RA0_WSGRB0_WS64_WG32_8_1_WGMXCC1";

inline constexpr codegen::KernelDescriptor k0_reference_descriptor{
    .symbol=k0_reference_symbol,
    .registers={76,27,32,4},
    .group_segment_bytes=k0_entry_inputs.lds_bytes,
    .style=codegen::DeclarationStyle::tensile,
    .preload=codegen::KernargPreload{k0_entry_inputs.preload.dwords,k0_entry_inputs.preload.dword_offset},
    .kernargs_version=3,
};

} // namespace tensilelite::app
