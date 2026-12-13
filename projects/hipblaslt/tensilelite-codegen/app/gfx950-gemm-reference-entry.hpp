// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "../reference-assembly.hpp"

namespace tensilelite::codegen {

inline constexpr unsigned gfx950_value_register_first=6;
inline constexpr unsigned gfx950_value_register_count=12;

struct Gfx950GemmEntryRegisters {
    Reg local_write_a,local_write_b,global_read_a,global_read_b,local_read_a,local_read_b,serial;
    unsigned srd_shift_a,srd_shift_b;
    unsigned staging_words_a=4, staging_words_b=4;
};

inline std::vector<ReferenceAlias> gfx950_gemm_tile_aliases() {
    return {{"sgprSrdA",s(48,4)},{"sgprSrdB",s(52,4)},
            {"sgprShadowLimitA",s(56,2)},{"sgprShadowLimitB",s(58,2)},
            {"sgprStaggerUIter",s(47)},{"sgprWrapUA",s(60,2)},{"sgprWrapUB",s(62,2)},
            {"sgprGlobalReadIncsA",s(64)},{"sgprGlobalReadIncsB",s(65)}};
}

inline std::vector<ReferenceSection> gfx950_gemm_entry_assignments(
    const kernel::configuration& config,const Gfx950GemmEntryRegisters& registers) {
    return {
        {"label_ASM_Start:  /// Main body of the asm kernel\n"
         "\n" + reference_banner("VGPR Assignments for MX"), {
            {"vgprMXSBase",v(0)}
        }, {}},
        {"\n" + reference_banner("VGPR Macro Assignments for MX") + "\n" + reference_banner("VGPR Assignments") + "/* ValuC range: [0-0), serializedStore enabled */\n", {
            {"vgprValuC",v(0,12)}
        }, {}},
        {"/* ValuA/B   Xn=PLR buffer idx,  In=InnerUnroll idx */\n", {
            {"vgprBase",v(gfx950_value_register_first,gfx950_value_register_count+registers.staging_words_a+registers.staging_words_b)},
            {"vgprLocalWriteAddrA",registers.local_write_a},
            {"vgprLocalWriteAddrB",registers.local_write_b},
            {"vgprGlobalReadOffsetA",registers.global_read_a},
            {"vgprGlobalReadOffsetB",registers.global_read_b},
            {"vgprLocalReadAddrA",registers.local_read_a},
            {"vgprLocalReadAddrB",registers.local_read_b},
            {"vgprSerial",registers.serial}
        }, {}},
        {"\n" + reference_banner("VGPR Macro Assignments"), {
            {"vgprValuA_X0_I0_BASE",ReferenceRelativeAlias{"vgprBase",0}},
            {"vgprValuB_X0_I0_BASE",ReferenceRelativeAlias{"vgprBase",4}},
            {"vgprValuB_X0_I0_D0_PACK",ReferenceRelativeAlias{"vgprBase",8}},
            {"vgprG2LA_BASE",ReferenceRelativeAlias{"vgprBase",gfx950_value_register_count}},
            {"vgprG2LB_BASE",ReferenceRelativeAlias{"vgprBase",gfx950_value_register_count+registers.staging_words_a}},
            {"vgprValuA_X0_I0",ReferenceRelativeAlias{"vgprValuA_X0_I0_BASE",0}},
            {"vgprValuA_X1_I0",ReferenceRelativeAlias{"vgprValuA_X0_I0_BASE",2}},
            {"vgprValuB_X0_I0",ReferenceRelativeAlias{"vgprValuB_X0_I0_BASE",0}},
            {"vgprValuB_X1_I0",ReferenceRelativeAlias{"vgprValuB_X0_I0_BASE",2}},
            {"vgprValuB_X0_I0_D1",ReferenceRelativeAlias{"vgprValuB_X0_I0_D0_PACK",0}},
            {"vgprValuB_X1_I0_D1",ReferenceRelativeAlias{"vgprValuB_X0_I0_D0_PACK",2}},
            {"vgprG2LA",ReferenceRelativeAlias{"vgprG2LA_BASE",0}},
            {"vgprG2LB",ReferenceRelativeAlias{"vgprG2LB_BASE",0}}
        }, {}},
        {"\n" + reference_banner("SGPR Assignments"), {
            {"sgprKernArgAddress",s(0,2)},
            {"sgprWorkGroup0",s(2,3)},
            {"sgprWorkGroup1",s(3)},
            {"sgprWorkGroup2",s(4)},
            {"sgprArgType",s(5)},
            {"sgprGSUSumIdx",s(6,2)},
            {"sgprGSULog2BpeC",s(8)},
            {"sgprGSULog2BpeD",s(9)},
            {"sgprStaggerU",s(10)},
            {"sgprWGM",s(11)},
            {"sgprLoopCounterL",s(12)},
            {"sgprOrigLoopCounter",s(13)},
            {"sgprSrdD",s(16,4)},
            {"sgprSrdC",s(20,4)},
            {"sgprNumWorkGroups0",s(14)},
            {"sgprNumWorkGroups1",s(15)},
            {"sgprSizesFree",s(24,3)},
            {"sgprSizesSum",s(27)},
            {"sgprAddressA",s(28,2)},
            {"sgprAddressB",s(30,2)},
            {"sgprStridesA",s(32,2)},
            {"sgprStridesB",s(34,2)},
            {"sgprAlpha",s(36,2)},
            {"sgprBeta",s(37)},
            {"sgprAddressD",s(38,2)},
            {"sgprAddressC",s(40,2)},
            {"sgprStridesD",s(42,2)},
            {"sgprStridesC",s(44,2)},
            {"sgprGSU",s(46)}
        }, {}},
        {"\n"
         "/* Size Assignments */\n", {
            {"sgprSizeI",ReferenceRelativeAlias{"sgprSizesFree",0}},
            {"sgprSizeJ",ReferenceRelativeAlias{"sgprSizesFree",1}},
            {"sgprSizeK",ReferenceRelativeAlias{"sgprSizesFree",2}},
            {"sgprSizeL",ReferenceRelativeAlias{"sgprSizesSum",0}}
        }, {}},
        {"\n"
         "/* Stride Assignments */\n", {
            {"constStrideD0I",std::int64_t{1}},
            {"sgprStrideD1J",ReferenceRelativeAlias{"sgprStridesD",0}},
            {"sgprStrideDK",ReferenceRelativeAlias{"sgprStridesD",1}},
            {"constStrideC0I",std::int64_t{1}},
            {"sgprStrideC1J",ReferenceRelativeAlias{"sgprStridesC",0}},
            {"sgprStrideCK",ReferenceRelativeAlias{"sgprStridesC",1}},
            {"constStrideAL",std::int64_t{1}},
            {"sgprStrideA0I",ReferenceRelativeAlias{"sgprStridesA",0}},
            {"sgprStrideAK",ReferenceRelativeAlias{"sgprStridesA",1}},
            {"constStrideB1J",std::int64_t{1}},
            {"sgprStrideBL",ReferenceRelativeAlias{"sgprStridesB",0}},
            {"sgprStrideBK",ReferenceRelativeAlias{"sgprStridesB",1}}
        }, {}},
        {"\n", {
            {"MT0",std::int64_t{config.macro_tile[0]}},
            {"MT1",std::int64_t{config.macro_tile[1]}},
            {"DepthU",std::int64_t{config.depth_u}}
        }, {}},
        {"/* Number of elements to shift-left SRD */\n", {
            {"SrdShiftLeftA",std::int64_t{registers.srd_shift_a}},
            {"SrdShiftLeftB",std::int64_t{registers.srd_shift_b}}
        }, {}},
        {"/* 2GB limit - set offsets to -1 to exceed this and clamp */\n", {
            {"BufferLimit",std::int64_t{0xffffffff},true},
            {"BufferOOB",std::int64_t{0xfffff000},true}
        }, {}},
        {"\n"
         "/******************************************/\n"
         "/* Bits 127:96 of SRD.                    */\n"
         "/* hex: 0x20000                           */\n"
         "/* dst_sel_x (3b): 0                      */\n"
         "/* dst_sel_y (3b): 0                      */\n"
         "/* dst_sel_z (3b): 0                      */\n"
         "/* dst_sel_w (3b): 0                      */\n"
         "/* num_format (3b): 0                     */\n"
         "/* data_format (4b): 4                    */\n"
         "/* user_vm_enable (1b): 0                 */\n"
         "/* user_vm_mode (1b): 0                   */\n"
         "/* index_stride (2b): 0                   */\n"
         "/* add_tid_enable (1b): 0                 */\n"
         "/* _unusedA (3b): 0                       */\n"
         "/* nv (1b): 0                             */\n"
         "/* _unusedB (2b): 0                       */\n"
         "/* type (2b): 0                           */\n"
         "/******************************************/\n", {
            {"Srd127_96",std::int64_t{0x20000},true}
        }, {}},
        {"\n"
         "/* Global Offset A */\n"
         "\n"
         "/* Global Offset B */\n"
         "\n", {}, {}}
    };
}

}
