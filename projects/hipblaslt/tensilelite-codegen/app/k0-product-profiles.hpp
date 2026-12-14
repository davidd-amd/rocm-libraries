// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../d-store-cache-policy.hpp"
#include "kernel-configurations.hpp"

#include <optional>

namespace tensilelite::kernel {

enum class ordinary_profile_id { product_k0, k0_32x16 };

} // namespace tensilelite::kernel

namespace tensilelite::app {

struct k0_replay_profile {
    std::optional<kernel::ordinary_profile_id> product_id;
    std::string_view name, replay_symbol;
    codegen::kernel_configuration configuration;
    unsigned math_clocks_unrolled_loop;
    codegen::amdgpu_target target = codegen::gfx950_target;
    codegen::d_store_cache_policy d_cache_policy = codegen::d_store_cache_policy::temporal;
};

inline constexpr codegen::kernel_configuration ordinary_32x16_gfx950{
    {32, 16}, {2, 1}, {1, 1}, {16, 8, 1}, {}, 64, 32, 1, 7424, 0, {80, 31, 32, 4},
    codegen::matrix_layout_order::ba, codegen::launch_abi::ordinary_offsets, true, false};
static_assert(codegen::validate_configuration(ordinary_32x16_gfx950).empty());

// Standalone replay uses the fixed writer export. The product caller
// supplies the export from the resolved request through the binding.
inline constexpr k0_replay_profile product_k0_profile{
    kernel::ordinary_profile_id::product_k0,
    "product-k0",
    "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNT"
    "AB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMX"
    "SB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1"
    "_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXS"
    "B0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0"
    "_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2"
    "_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1"
    "_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB"
    "0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_V"
    "WA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1",
    ordinary_gfx950, 452,
};

inline constexpr k0_replay_profile k0_replay_profiles[]{
    product_k0_profile,
    // Derived from the incumbent writer's 32x16 parity capture; not a shipped solution.
    {
        kernel::ordinary_profile_id::k0_32x16,
        "k0-32x16",
        "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x16x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNT"
        "AB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMX"
        "SB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1"
        "_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXS"
        "B0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0"
        "_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2"
        "_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1"
        "_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB"
        "0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_V"
        "WA1_VWB1_WSGRA0_WSGRB0_WS64_WG16_8_1_WGMXCC1",
        ordinary_32x16_gfx950, 456,
    },
    // Controlled gfx942 incumbent replay with inline activation and normal
    // D stores. It shares K0's geometry; generation derives the target's
    // register usage. No product binding ID admits this test recipe.
    {
        std::nullopt,
        "k0-gfx942",
        "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB"
        "0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_"
        "DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA942_ICIW0_IU1_IA0_K"
        "1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPMn1"
        "_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM1_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_"
        "NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB"
        "1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_"
        "TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TP"
        "SN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_W"
        "SGRB0_WS64_WG32_8_1_WGMXCC1",
        ordinary_gfx950, 412, codegen::amdgpu_target{"gfx942"},
    },
    // The same fixture with NonTemporalD enabled by the incumbent recipe.
    {
        std::nullopt,
        "k0-gfx942-nt-d",
        "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB"
        "0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_"
        "DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA942_ICIW0_IU1_IA0_K"
        "1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPMn1"
        "_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM1_NTn1_NTA0_NTB0_NTC0_NTD4_NTE0_NTG0_NTMXSA0_"
        "NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB"
        "1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_"
        "TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TP"
        "SN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_W"
        "SGRB0_WS64_WG32_8_1_WGMXCC1",
        ordinary_gfx950, 412, codegen::amdgpu_target{"gfx942"}, codegen::d_store_cache_policy::non_temporal,
    },
};

} // namespace tensilelite::app
