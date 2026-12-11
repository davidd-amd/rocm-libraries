// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reduction-geometry.hpp"

#include "kernel-configurations.hpp"
#include "k0-descriptor.hpp"
#include "../entry.hpp"
#include "../reference-assembly.hpp"
#include "../register-allocation.hpp"

#include <span>

namespace tensilelite::app {

struct K0ReferenceLayout {
    codegen::KernelAssembly heading,config,entry_aliases,join_aliases;
    codegen::KernelAssembly alpha_guard,begin_tile,end_tile,trailer;

    auto spans() const {
        return std::array{&heading,&config,&entry_aliases,&join_aliases,&alpha_guard,&begin_tile,&end_tile,&trailer};
    }
};

namespace k0_reference_layout_detail {

namespace c=tensilelite::codegen;

struct Pin { std::string_view name; unsigned first, width, alignment; };

// Absolute assignments from the original writer's allocation order. Separate
// declaration markers do not reserve physical registers (serialized ValuC and MX).
inline constexpr Pin early_scalar[]={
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
inline constexpr Pin late_scalar[]={
    {"sgprSrdA",48,4,4},{"sgprSrdB",52,4,4},{"sgprShadowLimitA",56,2,2},
    {"sgprShadowLimitB",58,2,2},{"sgprStaggerUIter",47,1,1},{"sgprWrapUA",60,2,2},
    {"sgprWrapUB",62,2,2},{"sgprGlobalReadIncsA",64,1,1},{"sgprGlobalReadIncsB",65,1,1},
};
inline constexpr Pin scalar_offsets[]{
    {"sgprScalarGlobalReadOffsetA",66,3,1},{"sgprScalarGlobalReadOffsetB",69,3,1},
};
inline constexpr Pin early_vector[]={
    {"vgprBase",6,20,1},{"vgprLocalWriteAddrA",2,1,1},{"vgprLocalWriteAddrB",3,1,1},
    {"vgprGlobalReadOffsetA",0,1,1},{"vgprGlobalReadOffsetB",1,1,1},
    {"vgprLocalReadAddrA",4,1,1},{"vgprLocalReadAddrB",5,1,1},{"vgprSerial",26,1,1},
};

inline c::RegisterAllocation reference_assignments(std::span<const Pin> vectors,
    std::span<const Pin> read_offsets) {
    std::vector<c::RegisterRole> roles;
    auto put=[&](auto&& pins,c::RegisterBank bank) {
        for (const auto& pin : pins)
            roles.push_back({pin.name,bank,pin.width,pin.alignment,{0,1},pin.first});
    };
    put(early_scalar,c::RegisterBank::sgpr);
    put(late_scalar,c::RegisterBank::sgpr);
    put(read_offsets,c::RegisterBank::sgpr);
    put(vectors,c::RegisterBank::vgpr);
    return c::allocate_registers(roles,{102,128,16});
}

inline c::KernelAssembly entry_aliases(const c::RegisterAllocation& allocated,std::span<const Pin> vectors,
    std::string_view symbol,const c::KernelConfiguration& config,std::array<unsigned,2> load_widths) {
    using c::ReferenceAlias;
    using c::ReferenceBanner;
    using c::ReferenceBlank;
    using c::ReferenceComment;
    using c::ReferenceInteger;
    using c::RegisterName;
    using c::RegisterOffset;
    c::KernelAssembly file{{
        c::ReferenceLabel{symbol,{}},c::ReferenceLabel{"label_ASM_Start","Main body of the asm kernel"},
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
    for (const auto& binding:vectors) out.emplace_back(std::in_place_type<ReferenceAlias>, binding.name,allocated.reg(binding.name));
    out.emplace_back(ReferenceBlank{});
    out.emplace_back(ReferenceBanner{"VGPR Macro Assignments"});
    const auto vgpr=name("vgprBase");
    const auto valu_a=printed_base("vgprValuA_X0_I0_BASE",vgpr,0,4);
    const auto valu_b=printed_base("vgprValuB_X0_I0_BASE",vgpr,4,4);
    const auto pack_b=printed_base("vgprValuB_X0_I0_D0_PACK",vgpr,8,4);
    const auto g2la=printed_base("vgprG2LA_BASE",vgpr,12,load_widths[0]);
    const auto g2lb=printed_base("vgprG2LB_BASE",vgpr,12+load_widths[0],load_widths[1]);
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
    out.emplace_back(std::in_place_type<ReferenceAlias>, "MT0",ReferenceInteger{config.tile[0]});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "MT1",ReferenceInteger{config.tile[1]});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "DepthU",ReferenceInteger{config.depth_u});
    out.emplace_back(ReferenceComment{"Number of elements to shift-left SRD"});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "SrdShiftLeftA",ReferenceInteger{config.global_read_width[0]});
    out.emplace_back(std::in_place_type<ReferenceAlias>, "SrdShiftLeftB",ReferenceInteger{config.global_read_width[1]});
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

inline c::KernelAssembly alpha_guard(const c::RegisterAllocation& allocated) {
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

} // namespace k0_reference_layout_detail

inline K0ReferenceLayout reference_layout(std::string_view symbol,const codegen::KernelConfiguration& config,
    std::span<const k0_reference_layout_detail::Pin> vectors,
    std::span<const k0_reference_layout_detail::Pin> read_offsets={},
    std::array<unsigned,2> load_widths={4,4}) {
    using namespace k0_reference_layout_detail;
    const auto allocation=reference_assignments(vectors,read_offsets);
    c::KernelAssembly late;
    const auto append_aliases=[&](std::span<const Pin> pins) {
        for (const auto& binding:pins)
            late.sections.emplace_back(std::in_place_type<c::ReferenceAlias>, binding.name,allocation.reg(binding.name));
    };
    append_aliases(late_scalar);
    append_aliases(read_offsets);
    c::Sequence end;
    end.label("label_KernelEnd");
    end.emit("s_endpgm");
    return {
        {{c::ReferenceHeading{"gfx950",symbol}}},
        {{c::ReferenceConfig{config.registers,{4,1},{config.tile[0]/4,config.tile[1]},{1,1},
            config.global_read_width,{false,false},config.scalar_global_read_offsets}}},
        entry_aliases(allocation,vectors,symbol,config,load_widths),
        std::move(late),
        alpha_guard(allocation),
        {{c::ReferenceBlank{},c::ReferenceBanner{"Begin setupNewTile"},c::ReferenceBlank{}}},
        {{c::ReferenceBanner{"End setupNewTile"}}},
        {{c::ReferenceInstructions{std::move(end),{{},{{},"Kernel End"}}},
          c::ReferenceLabel{"label_ASM_End","The end of the kernel"}}},
    };
}

inline K0ReferenceLayout k0_reference_layout(const codegen::KernelConfiguration& config=ordinary_gfx950,
    std::string_view symbol=k0_reference_symbol) {
    using namespace k0_reference_layout_detail;
    const auto geometry=resolve_k0_reduction_geometry(config);
    auto vectors=std::to_array(early_vector);
    vectors.front().width=geometry.serial().first-vectors.front().first;
    vectors.back().first=geometry.serial().first;
    auto offsets=std::to_array(scalar_offsets);
    offsets[0].width=geometry.loads[0]-1;
    offsets[1].first=offsets[0].first+offsets[0].width;
    offsets[1].width=geometry.loads[1]-1;
    return reference_layout(symbol,config,vectors,offsets,geometry.loads);
}

} // namespace tensilelite::app
