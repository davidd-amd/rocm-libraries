// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <bit>

#include "reference-assembly.hpp"

#include <optional>

namespace tensilelite::codegen {
struct LaunchHeaderBindings {
    Reg group_count, argument_type, split_config;
};

struct GroupedSelectionRegisters {
    Reg route_scratch, ordinal, stride, dimensions, table_cursor,
        offset, accumulated, tiles_mn, tiles_n, remainder;
};

struct GroupedRouteNames {
    std::string entry, external_stride, stride_join, single_group, loop, found;
    std::string external_load, loaded, route_join;
    std::string table_base, workgroup, argument_type, split_config;
};

struct GroupedSelection {
    ReferenceProgram instructions;
    Reg problem_index, local_workgroup, table_base, group_count, dimensions;
};

struct PackedRecordLayout {
    unsigned size, table_entry_bytes, first_load_offset, second_load_offset;

    constexpr void validate() const {
        constexpr unsigned first_load_bytes=16*4;
        constexpr unsigned second_load_bytes=2*4;
        if(table_entry_bytes!=4 || size%4 || first_load_offset%4 || second_load_offset%4 ||
           first_load_offset>size || first_load_bytes>size-first_load_offset ||
           second_load_offset>size || second_load_bytes>size-second_load_offset ||
           second_load_offset<first_load_offset+first_load_bytes)
            throw std::invalid_argument("grouped packed record layout");
    }
};

struct PackedLoadRegisters { Reg dimensions, first_load, second_load; };

enum class ArgumentRoute { Ordinary, GroupedPacked, GroupedExternal };
struct RoutedFields {
    Reg m, n, batch_count, k, a, b, c, d, alpha, beta;
    Reg stride_a0, stride_a1, stride_b0, stride_b1;
    Reg stride_c0, stride_c1, stride_d0, stride_d1;
};
struct RoutedArguments {
    ReferenceProgram instructions, join;
    ArgumentRoute route;
    Reg local_workgroup, record_base;
    std::optional<Reg> live_problem_index;
    RoutedFields fields;
    std::optional<std::array<Reg,4>> batch_byte_offsets;
};

struct GroupedRecordPosition { unsigned index, local_workgroup; std::uint64_t byte_offset; };

inline std::optional<GroupedRecordPosition> select_grouped_record(
    std::span<const unsigned> workgroup_counts, unsigned workgroup, const PackedRecordLayout& layout) {
    layout.validate();
    if(workgroup_counts.size()>0x3fffffffu)
        throw std::invalid_argument("grouped record count exceeds the launch header");
    for(unsigned index=0;index<workgroup_counts.size();++index) {
        if(workgroup<workgroup_counts[index])
            return GroupedRecordPosition{index,workgroup,
                std::uint64_t(workgroup_counts.size())*layout.table_entry_bytes+
                std::uint64_t(index)*layout.size};
        workgroup-=workgroup_counts[index];
    }
    return std::nullopt;
}

inline void validate_grouped_registers(Reg workgroup, Reg table_base, LaunchHeaderBindings header,
                                      const GroupedSelectionRegisters& r) {
    const auto live=std::array{workgroup,table_base,header.group_count,header.argument_type,
        header.split_config,r.route_scratch,r.ordinal,r.stride,r.dimensions,r.table_cursor,
        r.offset,r.accumulated,r.tiles_mn,r.tiles_n,r.remainder};
    const auto widths=std::array{1u,2u,1u,1u,1u,1u,1u,1u,4u,2u,1u,1u,1u,1u,1u};
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=widths[i] || reg.first%reg.width)
            throw std::invalid_argument("grouped selection register shape");
        for(std::size_t j=0;j<i;++j)
            if(reg.first<live[j].first+live[j].width && live[j].first<reg.first+reg.width)
                throw std::invalid_argument("overlapping grouped selection registers");
    }
}

inline void emit_grouped_tile_count(ReferenceProgram& p, const GroupedSelectionRegisters& r,
                                    Reg gsu, Reg split_scratch, const std::string& gsu_name,
                                    std::array<unsigned,2> macro_tile) {
    using Number=std::int64_t;
    p.emit("s_waitcnt",{std::string("lgkmcnt(0)")});
    const auto tiles_for=[&](Reg tiles,Reg dimension,unsigned tile_size) {
        const auto describe=[&](std::string_view symbol, Reg result) {
            std::ostringstream comment;
            comment<<"// "<<result<<" = "<<dimension<<symbol<<tile_size;
            return comment.str();
        };
        p.emit("s_lshr_b32",{tiles,dimension,Number(std::countr_zero(tile_size))},{.comment=describe(" / ",tiles)});
        p.emit("s_and_b32",{r.remainder,Number(tile_size-1),dimension},{.comment=describe(" % ",r.remainder)});
        p.emit("s_addc_u32",{tiles,tiles,Number(0)});
    };
    tiles_for(r.tiles_mn,r.dimensions.part(0),macro_tile[0]);
    tiles_for(r.tiles_n,r.dimensions.part(1),macro_tile[1]);
    p.emit("s_mul_i32",{r.tiles_mn,r.tiles_mn,r.tiles_n});
    p.emit("s_mul_i32",{r.tiles_mn,r.tiles_mn,r.dimensions.part(2)});
    p.emit("s_and_b32",{split_scratch,gsu,Number(0xfff)},
           {.comment="// Restore GSU",.operands={{},ReferenceRegister{gsu_name},HexImmediate{}}});
    p.emit("s_mul_i32",{r.tiles_mn,r.tiles_mn,split_scratch});
    p.emit("s_add_u32",{r.accumulated,r.accumulated,r.tiles_mn});
}

inline GroupedSelection emit_grouped_selection(
    LaunchHeaderBindings header, Reg workgroup, Reg table_base, const GroupedSelectionRegisters& r,
    const PackedRecordLayout& packed, unsigned external_record_size, const GroupedRouteNames& names,
    std::array<unsigned,2> macro_tile={32,32}) {
    packed.validate();
    if(!std::has_single_bit(macro_tile[0]) || !std::has_single_bit(macro_tile[1]))
        throw std::invalid_argument("grouped macro tile dimensions must be powers of two");
    if(external_record_size<16 || external_record_size%4)
        throw std::invalid_argument("grouped external record size");
    validate_grouped_registers(workgroup,table_base,header,r);
    using Number=std::int64_t;
    const ReferenceRegister kernarg{names.table_base}, wg{names.workgroup};
    const auto problem_index=r.table_cursor.part(1);
    const auto earlier_groups=r.table_cursor.part(0);
    GroupedSelection result{{},problem_index,workgroup,table_base,header.group_count,r.dimensions};
    auto& p=result.instructions;

    const auto branch_external=[&](std::string label,std::string before) {
        p.emit("s_and_b32",{r.route_scratch,header.argument_type,Number(0xff)},{
            .before=std::move(before),.comment="// mask ArgType domain (bits 8+ = TDM wave id)",
            .operands={{},ReferenceRegister{names.argument_type},HexImmediate{}}});
        p.emit("s_cmp_eq_u32",{r.route_scratch,Number(2)},{.comment="// ArgType == 2 ?"});
        p.emit("s_cbranch_scc1",{std::move(label)},{.comment="// branch if ArgType == 2"});
    };
    const auto prefetch=[&] {
        p.emit("s_load_dwordx4",{r.dimensions,r.table_cursor,r.offset});
    };

    p.label(names.entry);
    branch_external(names.external_stride,"\n/* Check if custom structure pointer is null */\n");
    p.emit("s_mov_b32",{r.stride,Number(packed.size)},{.comment="// KernArgAddressOffset"});
    p.emit("s_mul_i32",{r.offset,header.group_count,Number(packed.table_entry_bytes)});
    p.emit("s_mov_b64",{r.table_cursor,table_base},{.operands={{},kernarg}});
    p.emit("s_branch",{names.stride_join});
    p.label(names.external_stride);
    p.emit("s_mov_b32",{r.stride,Number(external_record_size)});
    p.emit("s_mov_b32",{r.offset,Number(0)});
    p.emit("s_mov_b64",{r.table_cursor,table_base},{.operands={{},kernarg}});
    p.label(names.stride_join);

    p.emit("s_mov_b32",{r.ordinal,Number(1)},{.before="\n/* Grouped Gemm:: prefetch 1 arg load */\n"});
    p.emit("s_mov_b32",{r.accumulated,Number(0)});
    prefetch();
    p.emit("s_cmpk_eq_u32",{header.group_count,Number(1)},{.comment="// if gemm_count is 1?"});
    p.emit("s_cbranch_scc1",{names.single_group});

    p.label(names.loop,{
        .before="\n/* Grouped Gemm:: accumulate numTiles for each gemm */\n/* Grouped Gemm:: loop start */\n"});
    emit_grouped_tile_count(p,r,header.split_config,r.tiles_n,names.split_config,macro_tile);
    p.emit("s_cmp_lt_u32",{workgroup,r.accumulated},{.operands={wg}});
    p.emit("s_cbranch_scc1",{names.found});
    p.emit("s_add_u32",{r.offset,r.offset,r.stride});
    prefetch();
    p.emit("s_add_u32",{r.ordinal,r.ordinal,Number(1)});
    p.emit("s_cmp_lt_u32",{r.ordinal,header.group_count});
    p.emit("s_cbranch_scc1",{names.loop});

    p.label(names.single_group,{.before="\n/* Grouped Gemm:: noLoadLoop */\n"});
    emit_grouped_tile_count(p,r,header.split_config,earlier_groups,names.split_config,macro_tile);
    p.label(names.found,{.before="\n/* Grouped Gemm:: gemmIndex found */\n"});
    p.emit("s_sub_u32",{problem_index,r.ordinal,Number(1)});
    p.emit("s_sub_u32",{earlier_groups,r.accumulated,r.tiles_mn});
    p.emit("s_sub_u32",{workgroup,workgroup,earlier_groups},{.operands={wg,wg}});
    branch_external(names.external_load,"/* Check if custom structure pointer is null */\n");
    p.trailer="\n";
    return result;
}

inline RoutedArguments emit_grouped_arguments(
    const GroupedSelection& selection,const PackedRecordLayout& layout,const PackedLoadRegisters& r,
    const GroupedRouteNames& names) {
    layout.validate();
    const auto registers=std::array{selection.table_base,selection.problem_index,selection.group_count,
        selection.local_workgroup,r.dimensions,r.first_load,r.second_load};
    const auto widths=std::array{2u,1u,1u,1u,4u,16u,2u};
    for(std::size_t i=0;i<registers.size();++i) {
        const auto reg=registers[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=widths[i] || (reg.width>1 && reg.first%2))
            throw std::invalid_argument("grouped packed load register shape");
        for(std::size_t j=0;j<i;++j)
            if(reg.first<registers[j].first+registers[j].width &&
               registers[j].first<reg.first+reg.width)
                throw std::invalid_argument("overlapping grouped packed load registers");
    }
    using Number=std::int64_t;
    const auto& base=selection.table_base;
    const auto pair=[](Reg reg,unsigned i) { return s(reg.part(i).first,2); };
    const ReferenceRegister addr{names.table_base}, addr_hi{names.table_base,1};
    RoutedArguments result{{},{},ArgumentRoute::GroupedPacked,selection.local_workgroup,base,
        std::nullopt,{
            r.dimensions.part(0),r.dimensions.part(1),r.dimensions.part(2),r.dimensions.part(3),
            pair(r.first_load,0),pair(r.first_load,2),pair(r.first_load,12),pair(r.first_load,10),
            r.first_load.part(8),r.first_load.part(9),
            r.first_load.part(4),r.first_load.part(5),r.first_load.part(6),r.first_load.part(7),
            r.second_load.part(0),r.second_load.part(1),r.first_load.part(14),r.first_load.part(15)},
        std::nullopt};
    auto& p=result.instructions;
    p.emit("s_lshl2_add_u32",{base.part(0),selection.group_count,base.part(0)},{
        .before="/* Grouped Gemm: offset argument address to gemm */\n"
                "/* Grouped Gemm: offset address from wg_table_start to args_start */\n",
        .operands={addr,{},addr}});
    p.emit("s_addc_u32",{base.part(1),base.part(1),Number(0)},{.operands={addr_hi,addr_hi}});
    p.emit("s_mul_i32",{selection.problem_index,selection.problem_index,Number(layout.size)},{
        .before="/* Grouped Gemm: offset address from args_start to gemm_start */\n",
        .comment="// KernArgAddressOffset"});
    p.emit("s_add_u32",{base.part(0),base.part(0),selection.problem_index},{.operands={addr,addr}});
    p.emit("s_addc_u32",{base.part(1),base.part(1),Number(0)},{.operands={addr_hi,addr_hi}});
    p.emit("s_load_dwordx16",{r.first_load,base,Number(layout.first_load_offset)},{
        .before="\n/* Load Kernel Args */\n",.comment="// "+std::to_string(layout.first_load_offset),
        .operands={{},addr}});
    const Slot trailing_strides{{"packed c strides",Value::U64},layout.second_load_offset};
    const auto load=load_argument(trailing_strides,r.second_load,base);
    const auto& load_op=std::get<Instruction>(load.nodes().front());
    p.emit(load_op.opcode,{load_op.operands[0],load_op.operands[1],load_op.operands[2]},{
        .comment="// "+std::to_string(layout.second_load_offset),.operands={{},addr}});
    p.emit("s_branch",{names.loaded});
    result.join.label(names.route_join);
    return result;
}
}
