// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "app/k0-generate.hpp"
#include "probe.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
// The standalone replay uses the fixed product K0 export. The product
// caller supplies the export from the resolved request through the binding.
constexpr std::string_view product_k0_replay_symbol=
    "Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNT"
    "AB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMX"
    "SB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1"
    "_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXS"
    "B0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0"
    "_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2"
    "_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1"
    "_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB"
    "0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_V"
    "WA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1";
}

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    namespace kernel=tensilelite::kernel;
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    const bool config_mode=argc==5 && std::string_view(argv[1])=="--emit-config" &&
        std::string_view(argv[3])=="--output";
    const bool batched=request=="--emit-batched-compute-probe";
    if (!config_mode && request!="--emit-k0" && !batched && request!="--emit-compute-probe") {
        std::cerr<<"Usage: generator --emit-k0|--emit-compute-probe|--emit-batched-compute-probe PATH\n       generator --emit-config k0|k1|product-k0 --output PATH\n";
        return 2;
    }
    try {
        const std::filesystem::path output=argv[config_mode ? 4 : 2];
        if (std::filesystem::exists(std::filesystem::symlink_status(output))) {
            std::cerr<<"Refusing to overwrite an existing output.\n";
            return 2;
        }
        if (config_mode || request=="--emit-k0") {
            auto selected=kernel::k0_request;
            if (config_mode) selected.solution=argv[2];
            const auto generated=selected.solution=="product-k0"
                ? kernel::generate_product_k0(product_k0_replay_symbol) : kernel::generate(selected);
            if (const auto* error=std::get_if<kernel::generation_error>(&generated)) {
                std::cerr<<error->message<<'\n';
                return 1;
            }
            std::ofstream destination(output,std::ios::binary);
            destination<<std::get<kernel::generated>(generated).primary.source;
            destination.close();
            if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
            return 0;
        }
        const auto mode=batched?codegen::ComputeProbeMode::batched:codegen::ComputeProbeMode::compute;
        const auto probe=codegen::build_compute_probe(
            mode,tensilelite::app::k0_compute_probe_argument_slots,
            codegen::reference_probe_register_pins(mode),codegen::WavefrontSize::wave64);
        std::ofstream destination(output);
        codegen::declarations(destination,probe.symbol,probe.body,tensilelite::app::k0_launch_argument_layout,probe.usage);
        if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
