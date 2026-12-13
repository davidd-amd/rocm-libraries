// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reference-declarations.hpp"

namespace tensilelite::codegen {

inline void write_gemm_preamble(std::ostream& out,const ReferenceMetadata& metadata,const ReferenceConfig& banner,
                                layout_view layout,const KernelEntry& entry,std::span<const ReferenceSection> sections,
                                std::span<const ReferenceAlias> aliases,std::streamoff* body_start=nullptr) {
    const auto symbol=metadata.kernel.symbol;
    render_reference_header(out,{std::string(symbol),"amdgcn-amd-amdhsa--gfx950"});
    emit_descriptor_directives(out,metadata.kernel,layout,DescriptorStyle::Reference);
    render_reference_config(out,banner);
    emit_reference_metadata(out,metadata,layout);
    out<<symbol<<":\n";
    if(body_start) *body_start=out.tellp();
    render_reference_sections(out,sections);
    for(const auto* region:{&entry.ordinary,&entry.preload,&entry.common})
        render_reference_program(out,*region,aliases);
}

namespace k0 {

// Symbol selected by solution zero of the pinned TL-02 writer request.
inline constexpr std::string_view kernel_symbol=
    "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_"
    "AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_"
    "DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_K1_LDSSI0_LDSTI0_"
    "LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_"
    "MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_"
    "NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_"
    "PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SK0_SKFTR0_SKFDPO0_SKWS0_SKXCCM0_SNLL0_SIP1_SGRO0_TDMI0_"
    "TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TLDS1_"
    "TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_"
    "8_1_WGMXCC1";

inline void write_preamble(std::ostream& out,std::string_view symbol,const KernelEntry& entry,
                           std::span<const ReferenceAlias> aliases,
                           const kernel::configuration& config=app::k0_configuration) {
    auto banner=reference_config;
    banner.subgroup_m=config.workgroup[1];
    banner.subgroup_n=config.workgroup[0];
    write_gemm_preamble(out,reference_declarations(symbol,config),banner,config.launch_layout,entry,
                        entry_assignments(config),aliases);
}
}
}
