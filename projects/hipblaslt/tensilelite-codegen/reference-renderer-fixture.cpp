// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "entry.hpp"
#include "reference-assembly.hpp"
#include "register-allocation.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace c = tensilelite::codegen;

// Captured request identity for this CPU fixture. The renderer accepts a symbol from its caller.
constexpr std::string_view kernel_symbol =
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

struct Pin { std::string_view name; unsigned first, width, alignment; };

// Absolute assignments from the original writer's allocation order. Separate
// declaration markers do not reserve physical registers (serialized ValuC and MX).
constexpr Pin early_scalar[]={
    {"sgprKernArgAddress",0,2,2},{"sgprWorkGroup0",2,1,1},{"sgprWorkGroup1",3,1,1},
    {"sgprWorkGroup2",4,1,1},{"sgprArgType",5,1,1},{"sgprGSUSumIdx",6,2,2},
    {"sgprGSULog2BpeC",8,1,1},{"sgprGSULog2BpeD",9,1,1},{"sgprStaggerU",10,1,1},
    {"sgprWGM",11,1,1},{"sgprLoopCounterL",12,1,1},{"sgprOrigLoopCounter",13,1,1},
    {"sgprSrdD",16,4,4},{"sgprSrdC",20,4,4},{"sgprNumWorkGroups0",14,1,1},
    {"sgprNumWorkGroups1",15,1,1},{"sgprSizesFree",24,3,1},{"sgprSizesSum",27,1,1},
    {"sgprAddressA",28,2,2},{"sgprAddressB",30,2,2},{"sgprStridesA",32,2,2},
    {"sgprStridesB",34,2,2},{"sgprAlpha",36,1,1},{"sgprBeta",37,1,1},
    {"sgprAddressD",38,2,2},{"sgprAddressC",40,2,2},{"sgprStridesD",42,2,2},
    {"sgprStridesC",44,2,2},{"sgprGSU",46,1,1},
};
constexpr Pin late_scalar[]={
    {"sgprSrdA",48,4,4},{"sgprSrdB",52,4,4},{"sgprShadowLimitA",56,2,2},
    {"sgprShadowLimitB",58,2,2},{"sgprStaggerUIter",47,1,1},{"sgprWrapUA",60,2,2},
    {"sgprWrapUB",62,2,2},{"sgprGlobalReadIncsA",64,1,1},{"sgprGlobalReadIncsB",65,1,1},
    {"sgprScalarGlobalReadOffsetA",66,3,1},{"sgprScalarGlobalReadOffsetB",69,3,1},
};
constexpr Pin early_vector[]={
    {"vgprBase",6,20,1},{"vgprLocalWriteAddrA",2,1,1},{"vgprLocalWriteAddrB",3,1,1},
    {"vgprGlobalReadOffsetA",0,1,1},{"vgprGlobalReadOffsetB",1,1,1},
    {"vgprLocalReadAddrA",4,1,1},{"vgprLocalReadAddrB",5,1,1},{"vgprSerial",26,1,1},
};

c::RegisterAllocation reference_assignments() {
    std::vector<c::RegisterRole> roles;
    auto put=[&](auto&& pins,c::RegisterBank bank) {
        for (const auto& pin : pins)
            roles.push_back({pin.name,bank,pin.width,pin.alignment,{0,1},pin.first});
    };
    put(early_scalar,c::RegisterBank::sgpr);
    put(late_scalar,c::RegisterBank::sgpr);
    put(early_vector,c::RegisterBank::vgpr);
    return c::allocate_registers(roles,{102,128,16});
}

c::KernelAssembly entry_aliases(const c::RegisterAllocation& allocated) {
    using c::ReferenceAlias;
    using c::ReferenceBanner;
    using c::ReferenceBlank;
    using c::ReferenceComment;
    using c::ReferenceInteger;
    using c::RegisterName;
    using c::RegisterOffset;
    c::KernelAssembly file{{
        c::ReferenceLabel{kernel_symbol,{}},c::ReferenceLabel{"label_ASM_Start","Main body of the asm kernel"},
        ReferenceBlank{},ReferenceBanner{"VGPR Assignments for MX"},
        ReferenceAlias{"vgprMXSBase",ReferenceInteger{0}},
        ReferenceBlank{},ReferenceBanner{"VGPR Macro Assignments for MX"},
        ReferenceBlank{},ReferenceBanner{"VGPR Assignments"},
        ReferenceComment{"ValuC range: [0-0), serializedStore enabled"},
        ReferenceAlias{"vgprValuC",ReferenceInteger{0}},
        ReferenceComment{"ValuA/B   Xn=PLR buffer idx,  In=InnerUnroll idx"},
    }};
    auto& out=file.sections;
    const auto name=[&](std::string_view id) { return RegisterName{id,allocated.reg(id)}; };
    const auto printed_base=[&](std::string_view id,RegisterName base,unsigned offset,unsigned width) {
        out.emplace_back(std::in_place_type<ReferenceAlias>, id,RegisterOffset{base,offset});
        const auto first=base.range.part(offset).first;
        return RegisterName{id,c::Reg{base.range.bank,first,width}};
    };
    for (const auto& binding:early_vector) out.emplace_back(std::in_place_type<ReferenceAlias>, binding.name,allocated.reg(binding.name));
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceBanner{"VGPR Macro Assignments"});
    const auto vgpr=name("vgprBase");
    const auto valu_a=printed_base("vgprValuA_X0_I0_BASE",vgpr,0,4);
    const auto valu_b=printed_base("vgprValuB_X0_I0_BASE",vgpr,4,4);
    const auto pack_b=printed_base("vgprValuB_X0_I0_D0_PACK",vgpr,8,4);
    const auto g2la=printed_base("vgprG2LA_BASE",vgpr,12,4);
    const auto g2lb=printed_base("vgprG2LB_BASE",vgpr,16,4);
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuA_X0_I0",RegisterOffset{valu_a,0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuA_X1_I0",RegisterOffset{valu_a,2});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuB_X0_I0",RegisterOffset{valu_b,0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuB_X1_I0",RegisterOffset{valu_b,2});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuB_X0_I0_D1",RegisterOffset{pack_b,0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprValuB_X1_I0_D1",RegisterOffset{pack_b,2});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprG2LA",RegisterOffset{g2la,0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "vgprG2LB",RegisterOffset{g2lb,0});
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceBanner{"SGPR Assignments"});
    for (const auto& binding:early_scalar) out.emplace_back(std::in_place_type<ReferenceAlias>, binding.name,allocated.reg(binding.name));
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceComment{"Size Assignments"});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprSizeI",RegisterOffset{name("sgprSizesFree"),0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprSizeJ",RegisterOffset{name("sgprSizesFree"),1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprSizeK",RegisterOffset{name("sgprSizesFree"),2});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprSizeL",RegisterOffset{name("sgprSizesSum"),0});
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceComment{"Stride Assignments"});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "constStrideD0I",ReferenceInteger{1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideD1J",RegisterOffset{name("sgprStridesD"),0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideDK",RegisterOffset{name("sgprStridesD"),1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "constStrideC0I",ReferenceInteger{1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideC1J",RegisterOffset{name("sgprStridesC"),0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideCK",RegisterOffset{name("sgprStridesC"),1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "constStrideAL",ReferenceInteger{1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideA0I",RegisterOffset{name("sgprStridesA"),0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideAK",RegisterOffset{name("sgprStridesA"),1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "constStrideB1J",ReferenceInteger{1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideBL",RegisterOffset{name("sgprStridesB"),0});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "sgprStrideBK",RegisterOffset{name("sgprStridesB"),1});
    out.emplace_back(ReferenceBlank{});
    constexpr std::array<unsigned,3> macro_tile_with_depth{32,32,32};
    out.emplace_back(std::in_place_type<ReferenceAlias>, "MT0",ReferenceInteger{macro_tile_with_depth[0]});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "MT1",ReferenceInteger{macro_tile_with_depth[1]});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "DepthU",ReferenceInteger{macro_tile_with_depth[2]});
    out.emplace_back(ReferenceComment{"Number of elements to shift-left SRD"});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "SrdShiftLeftA",ReferenceInteger{1});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "SrdShiftLeftB",ReferenceInteger{1});
    out.emplace_back(ReferenceComment{"2GB limit - set offsets to -1 to exceed this and clamp"});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "BufferLimit",ReferenceInteger{0xffffffff,c::IntegerStyle::hexadecimal});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "BufferOOB",ReferenceInteger{0xfffff000,c::IntegerStyle::hexadecimal});
    out.emplace_back(ReferenceBlank{});
    constexpr unsigned data_format=4;
    out.emplace_back(c::ReferenceSrdUpperWord{data_format<<15});
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceComment{"Global Offset A"});
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceComment{"Global Offset B"});
    out.emplace_back(ReferenceBlank{});
    return file;
}

c::KernelAssembly alpha_guard(const c::RegisterAllocation& allocated) {
    const c::RegisterName alpha{"sgprAlpha",allocated.reg("sgprAlpha")};
    const c::RegisterName length{"sgprSizesSum",allocated.reg("sgprSizesSum")};
    constexpr std::string_view nonzero="label_AlphaNonZero";
    const c::SymbolicRegister named_alpha{{alpha,0}};
    const c::SymbolicRegister named_length{{length,0},true};
    return c::KernelAssembly{{
        c::ReferenceComment{"Short circuit condition if Alpha == 0, then sumDims=0"},
        c::ReferenceInstructions{
            c::emit_alpha_zero_guard(alpha.range,length.range,nonzero,c::WavefrontSize::wave64),
            {{{{},named_alpha,{}},"s[Alpha] == 0.0f ?"},{{},"branch if s[Alpha] != 0"},
             {{named_length,{}},"Set summation dim=0 if Alpha == 0"},{}}
        },
    }};
}

std::array<c::KernelAssembly,8> sections() {
    const auto allocation=reference_assignments();
    c::KernelAssembly late;
    for (const auto& binding:late_scalar)
        late.sections.emplace_back(std::in_place_type<c::ReferenceAlias>, binding.name,allocation.reg(binding.name));
    c::Sequence end;
    end.label("label_KernelEnd");
    end.emit("s_endpgm");
    return {{
        {{c::ReferenceHeading{"gfx950",kernel_symbol}}},
        {{c::ReferenceConfig{{76,27,32,4},{4,1},{8,32},{1,1},{1,1},{false,false},true}}},
        entry_aliases(allocation),
        std::move(late),
        alpha_guard(allocation),
        {{c::ReferenceBlank{},c::ReferenceBanner{"Begin setupNewTile"},c::ReferenceBlank{}}},
        {{c::ReferenceBanner{"End setupNewTile"}}},
        {{c::ReferenceInstructions{std::move(end),{{},{{},"Kernel End"}}},
          c::ReferenceLabel{"label_ASM_End","The end of the kernel"}}},
    }};
}

}

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    try {
        const std::filesystem::path output=argv[1];
        if (!std::filesystem::create_directory(output)) throw std::runtime_error("output already exists");
        const auto owned=sections();
        for (std::size_t i=0;i<owned.size();++i) {
            std::ofstream file(output / (std::to_string(i+1)+".s"),std::ios::binary);
            file.exceptions(std::ios::failbit|std::ios::badbit);
            file << c::render_reference_assembly(owned[i]);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
