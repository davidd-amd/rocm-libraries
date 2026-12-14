// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

#include <bit>
#include <limits>

namespace tensilelite::codegen {

struct lds_tensor_layout {
    unsigned n_stride, k_stride, wave_divisor, wave_stride;
    unsigned write_columns, write_stride, pad_interval, pad_bytes, element_bytes, base_bytes;
    bool unroll_major;
    unsigned global_read_width=1, wave_write_repeats=0;
};

enum class static_tile_count { historical_f32, scalar_pow2 };

struct reduction_index_inputs {
    register_name serial, free_sizes;
    unsigned wave_size, mfma_n;
    std::array<unsigned, 2> waves_per_axis;
    unsigned waves_per_lsu, lsu_stride;
    std::array<symbolic_integer, 2> macro_tile;
    std::array<lds_tensor_layout, 2> layouts;
    std::array<register_pool_range, 2> grouped_vgpr_pool;
    register_pool_range grouped_agpr_pool;
    static_tile_count tile_count=static_tile_count::historical_f32;
};

struct reduction_index_registers {
    std::array<register_name, 2> read, write, tile_count;
    // Single VGPRs. Tile/unroll roles are scratch during local read setup;
    // local write setup establishes the values handed to batch addressing.
    std::array<register_operand, 2> lane_tile, lane_unroll, unroll_copy;
    std::array<register_operand, 4> divide; // Quotient, extent, divisor, product/remainder.
    register_operand lsu_stride; // One scalar register reused for the two LDS regions.
};

struct reduction_indices {
    kernel_assembly instructions;
    register_name read_a, read_b, write_a, write_b, tile_count_x, tile_count_y;
    register_operand lane_a_tile, lane_a_unroll, lane_b_tile, lane_b_unroll;
};

namespace index_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;

inline unsigned shift(unsigned power) {
    if (!std::has_single_bit(power)) throw std::invalid_argument("LDS layout requires a power of two");
    return std::countr_zero(power);
}

inline void validate(const reduction_index_inputs& in, const reduction_index_registers& r) {
    using batch_detail::shape;
    using batch_detail::no_overlap;
    shape(in.serial.range, operand_bank::vector, 1);
    in.free_sizes.range.validate();
    if (in.free_sizes.range.bank!=operand_bank::scalar || in.free_sizes.range.width<2)
        throw std::invalid_argument("LDS index free dimensions");
    for (const auto& value:in.macro_tile)
        if (value.value<=0 || value.value>std::numeric_limits<unsigned>::max())
            throw std::invalid_argument("LDS index macro tile dimension");
    const std::array vectors{r.read[0].range, r.read[1].range, r.write[0].range, r.write[1].range,
        r.lane_tile[0], r.lane_tile[1], r.lane_unroll[0], r.lane_unroll[1],
        r.unroll_copy[0], r.unroll_copy[1], r.divide[0], r.divide[1], r.divide[2], r.divide[3]};
    for (const auto reg:vectors) shape(reg, operand_bank::vector, 1);
    no_overlap(vectors, std::array{in.serial.range});
    const std::array scalars{r.tile_count[0].range, r.tile_count[1].range, r.lsu_stride};
    for (const auto reg:scalars) shape(reg, operand_bank::scalar, 1);
    no_overlap(scalars, std::array{in.free_sizes.range});
    for (const auto value:{in.wave_size, in.mfma_n, in.waves_per_axis[0], in.waves_per_axis[1], in.waves_per_lsu})
        (void)shift(value);
    if (in.mfma_n>in.wave_size || !in.lsu_stride)
        throw std::invalid_argument("LDS index geometry");
    for (unsigned i=0;i<in.layouts.size();++i) {
        const auto& t=in.layouts[i];
        for (const auto value:{t.n_stride, t.k_stride, t.wave_divisor, t.wave_stride, t.write_columns,
                t.pad_interval, t.pad_bytes, t.element_bytes, t.global_read_width})
            (void)shift(value);
        if (!t.write_stride || t.base_bytes%t.element_bytes ||
            (t.wave_write_repeats && (t.write_columns>in.wave_size ||
                t.wave_write_repeats>std::numeric_limits<unsigned>::max()/in.wave_size)) ||
            (!t.unroll_major &&
            in.lsu_stride>std::numeric_limits<unsigned>::max()/in.macro_tile[i].value))
            throw std::invalid_argument("LDS index tensor layout");
    }
}

inline std::string reg_string(register_operand reg) {
    return (reg.bank==operand_bank::scalar ? "s" : "v")+std::to_string(reg.first);
}

inline void banner(writer& w, std::string_view title) {
    w.assembly.sections.emplace_back(reference_banner{title});
}

inline void indented(writer& w, std::string text) {
    w.assembly.sections.emplace_back(reference_comment{std::move(text), reference_comment_style::line, 51});
}

inline void announce_grouped_pools(writer& w, const reduction_index_inputs& in) {
    const auto text=[](std::string_view type, register_pool_range range) {
        return "init: add "+std::string(type)+" ["+std::to_string(range.first)+"..."+
            std::to_string(range.first+range.count)+") to pool";
    };
    for (const auto range:in.grouped_vgpr_pool) w.comment(text("vgpr", range));
    w.comment(text("agpr", in.grouped_agpr_pool));
    w.blank();
}

inline void read_lane_assignment(writer& w, const reduction_index_inputs& in,
    const reduction_index_registers& r, unsigned i) {
    const auto& t=in.layouts[i];
    const auto offset=i==0 ? r.lane_tile[0] : r.lane_unroll[0];
    const auto lane=i==0 ? r.lane_unroll[0] : r.lane_tile[1];
    const auto wave=i==0 ? r.unroll_copy[0] : r.lane_unroll[1];
    const auto ns=std::to_string(t.n_stride), ks=std::to_string(t.k_stride);
    const auto serial=named(in.serial);
    const auto n_scale="1. N offset: nOffset = nIdx * nStride("+ns+")";
    w.comment(i==0 ? "lr0I" : "lr1J");
    w.op("0. thread id in wave: wtid = tid % wavelength("+std::to_string(in.wave_size)+")",
        "v_and_b32", lane, in.wave_size-1, serial);
    w.op("1. N offset: nIdx = wtid % MI_N("+std::to_string(in.mfma_n)+")",
        "v_and_b32", offset, in.mfma_n-1, lane);
    if (t.n_stride==1) indented(w, n_scale+" (multiplier is 1, do nothing)");
    else w.op(n_scale, "v_lshlrev_b32", offset, shift(t.n_stride), offset);
    w.comment("Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1");
    indented(w, "4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)");
    w.op("5. K offset: kIdx = wtid / (MIN("+std::to_string(in.mfma_n)+") * MIBB(1))",
        "v_lshrrev_b32", lane, shift(in.mfma_n), lane);
    w.op("5. K offset: lrKOffset = kIdx * mStride("+ks+"); 6. offset in wave: lrOffset = bnOffset + lrKOffset",
        "v_lshl_add_u32", offset, lane, shift(t.k_stride), offset);
    const auto waves=in.waves_per_axis[i];
    if (waves==1) return;
    w.op("7. wave offset in N dimen: wtid = tid / dividedForWaveId("+std::to_string(t.wave_divisor)+")",
        "v_lshrrev_b32", wave, shift(t.wave_divisor), serial);
    w.op("7. wave offset in M dimen: wtid0 = wtid / num1DWaves("+std::to_string(waves)+")",
        "v_and_b32", wave, waves-1, wave);
    w.op("7. wave offset in M dimen: wOffset = wtid0 * W0Stride("+std::to_string(t.wave_stride)+
        "); 7. final local read offset: flrOffset = lrOffset + WOffset",
        "v_lshl_add_u32", offset, wave, shift(t.wave_stride), offset);
}

inline void read_offset(writer& w, const reduction_index_inputs& in,
    const reduction_index_registers& r, unsigned i) {
    const auto& t=in.layouts[i];
    const auto local=i==0 ? r.lane_tile[0] : r.lane_unroll[0];
    const auto offset=i==0 ? r.lane_tile[1] : r.lane_tile[0];
    const auto padding=i==0 ? r.lane_unroll[1] : r.lane_tile[1];
    const auto out=named(r.read[i]);
    const auto range="LSU offset: stride = lsuStride("+std::to_string(in.lsu_stride)+")";
    const auto pad="Final Offset: padding "+std::to_string(t.pad_bytes)+" per block "+std::to_string(t.pad_interval);
    const auto mt=unsigned(in.macro_tile[i].value);
    w.block(i==0 ? "local read addresses: final offsets a" : "local read addresses: final offsets b");
    w.op(std::to_string(offset.first)+" = Serial / "+std::to_string(in.wave_size),
        "v_lshrrev_b32", offset, shift(in.wave_size), named(in.serial));
    w.op("LSU offset: Get LSU wave_id", "v_lshrrev_b32", offset, shift(in.waves_per_lsu), offset);
    w.op(t.unroll_major ? range+" when umlds==True" :
            range+"*(MT"+std::to_string(i)+"("+std::to_string(mt)+") + PAD"+std::to_string(i)+"(0))",
        "s_mov_b32", r.lsu_stride, in.lsu_stride*(t.unroll_major ? 1 : mt));
    w.op("LSU offset: lsuoffset = wave_id*lsuStride*(MT"+std::to_string(i)+"+PAD)",
        "v_mul_lo_u32", offset, r.lsu_stride, offset);
    w.op(i==0 ? "Final Offset: offset = (lro0+lsuoffset)*bpeDS" : "Final Offset: offset = (lro1+lsuoffset)*bpeDS",
        "v_add_u32", out, offset, local);
    w.op(" (multiple bpe)", "v_lshlrev_b32", out, shift(t.element_bytes), out);
    w.op(pad, "v_lshrrev_b32", padding, shift(t.pad_interval), out);
    w.op(pad, "v_lshl_add_u32", out, padding, shift(t.pad_bytes), out);
}

inline void write_assignment(writer& w, const reduction_index_inputs& in,
    const reduction_index_registers& r, unsigned i) {
    const auto& t=in.layouts[i];
    const auto n=std::to_string(t.write_columns);
    const std::string tc(1, char('A'+i));
    const auto column=r.lane_tile[i], unroll=r.lane_unroll[i];
    const auto quotient=i==0 ? column : unroll;
    const auto remainder=i==0 ? unroll : column;
    w.comment("LVC"+tc+" = "+n);
    w.comment(reg_string(unroll)+" = "+tc+"-unroll = serial"+(i==0 ? "%" : "/")+"LVC"+tc);
    const auto serial=named(in.serial);
    const auto temporary=r.unroll_copy[i];
    const bool separated=t.wave_write_repeats!=0;
    const auto source=separated ? std::to_string(temporary.first) : "Serial";
    const auto lane=separated ? batch_detail::operand(temporary) : serial;
    if (separated)
        w.op(reg_string(temporary)+" = v["+std::string(in.serial.name)+"] % "+std::to_string(in.wave_size),
            "v_and_b32", temporary, in.wave_size-1, serial);
    w.op(std::to_string(quotient.first)+" = "+source+" / "+n,
        "v_lshrrev_b32", quotient, shift(t.write_columns), lane);
    w.op(std::to_string(remainder.first)+" = "+source+" % "+n,
        "v_and_b32", remainder, t.write_columns-1, lane);
    if (separated) {
        const auto wave=r.lsu_stride;
        const auto lanes=in.wave_size/t.write_columns;
        w.op("WaveIdxWavefrontWidth", "v_readfirstlane_b32", wave, serial);
        w.op("WaveId", "s_lshr_b32", wave, wave, hex(shift(in.wave_size)));
        w.op("Each wave loads continuous lsp("+std::to_string(lanes)+")*nrp("+
            std::to_string(t.wave_write_repeats)+") columns", "s_mul_i32", wave, wave, lanes*t.wave_write_repeats);
        w.op("Add back to column index", "v_add_u32", quotient, wave, quotient);
    }
    if (t.global_read_width>1) {
        w.comment(i==0 ? "unroll *= glvw" : "tile *= glvw");
        w.op(reg_string(remainder)+" = "+reg_string(remainder)+" * "+std::to_string(t.global_read_width),
            "v_lshlrev_b32", remainder, shift(t.global_read_width), remainder);
    }
    w.op("copy for GlobalSplitU", "v_mov_b32", r.unroll_copy[i], unroll);
}

inline void write_offset(writer& w, const reduction_index_inputs& in,
    const reduction_index_registers& r, unsigned i) {
    const auto& t=in.layouts[i];
    const auto fast=i==0 ? r.unroll_copy[0] : r.lane_tile[1];
    const auto slow=i==0 ? r.lane_tile[0] : r.unroll_copy[1];
    const auto offset=named(r.write[i]);
    const auto scratch=r.divide[0];
    const auto pad="padding "+std::to_string(t.pad_bytes)+" per block "+std::to_string(t.pad_interval);
    w.block(i==0 ? "local write addresses: first offset a" : "local write addresses: first offset b");
    w.op(i==0 ? "lwAL**(DepthU_Compute + PAD)" : "lwBL**(MTB + PAD)",
        "v_mul_u32_u24", offset, hex(t.write_stride), slow);
    w.op(i==0 ? "lwFOA = (lwAA + lwAL*(DepthU+PAD))" : "lwFOB = (lwBB + lwBL*(MT1J+PAD))",
        "v_add_u32", offset, fast, offset);
    w.op(" (multiple bpe)", "v_lshlrev_b32", offset, shift(t.element_bytes), offset);
    w.op(pad, "v_lshrrev_b32", scratch, shift(t.pad_interval), offset);
    w.op(pad, "v_lshl_add_u32", offset, scratch, shift(t.pad_bytes), offset);
    if (t.base_bytes)
        w.op((i==0 ? std::string("lwFOA += LDS_OFFSET_A=") : std::string("lwFOB = lw1J + lwL*MT1J + LDS_OFFSET_B="))
                +std::to_string(t.base_bytes),
            "v_add_co_u32", offset, std::string_view("vcc"), hex(t.base_bytes), offset);
}

inline void grid_count(writer& w, const reduction_index_inputs& in, const reduction_index_registers& r) {
    if (in.tile_count==static_tile_count::scalar_pow2) {
        // The local split stride scratch is dead before tile count emission.
        // The product writer uses a carry so extent + tile - 1 cannot overflow.
        for (unsigned i=0;i<2;++i) {
            const auto dest=named(r.tile_count[i]), extent=named(in.free_sizes, i, 1, true);
            const auto tile=static_cast<unsigned>(in.macro_tile[i].value);
            const auto extent_text="s["+std::string(in.free_sizes.name)+"+"+std::to_string(i)+"]";
            const auto divisor=std::to_string(tile);
            w.op("s["+std::string(r.tile_count[i].name)+"] = "+extent_text+" / "+divisor,
                "s_lshr_b32", dest, extent, shift(tile));
            w.op(reg_string(r.lsu_stride)+" = "+extent_text+" % "+divisor,
                "s_and_b32", r.lsu_stride, tile-1, extent);
            w.op("Check if remainder > 0", "s_cmp_gt_u32", r.lsu_stride, 0);
            w.op("Increment if remainder > 0", "s_addc_u32", dest, dest, 0);
        }
        return;
    }
    const auto quotient=r.divide[0], extent=r.divide[1], divisor=r.divide[2], product=r.divide[3];
    for (unsigned i=0;i<2;++i) {
        const auto dim=std::to_string(i);
        w.op("set MT"+dim+" into sgpr", "v_mov_b32", divisor, in.macro_tile[i]);
        w.op("set Free"+dim+" size", "v_mov_b32", extent, named(in.free_sizes, i, 1, true));
        if (i) w.op("set back to numWorkGroup0", "v_readfirstlane_b32", named(r.tile_count[0]), quotient);
        const auto comment=reg_string(quotient)+" = ceil("+reg_string(extent)+" / "+reg_string(divisor)+")";
        w.op(comment, "v_cvt_f32_u32", quotient, divisor);
        w.op(comment, "v_rcp_iflag_f32", quotient, quotient);
        w.op(comment, "v_cvt_f32_u32", product, extent);
        w.op(comment, "v_mul_f32", quotient, quotient, product);
        w.op(comment, "v_cvt_u32_f32", quotient, quotient);
        w.op(comment, "v_mul_u32_u24", product, quotient, divisor);
        w.op(comment, "v_sub_u32", product, extent, product);
        w.op(comment, "v_cmp_ne_u32", std::string_view("vcc"), product, 0);
        w.op("ceil", "v_addc_co_u32", quotient, std::string_view("vcc"), quotient, 0, std::string_view("vcc"));
    }
    w.op("1 wait states", "s_nop", 0);
    w.op("set back to numWorkGroup1", "v_readfirstlane_b32", named(r.tile_count[1]), quotient);
}

} // namespace index_detail

// The first two dimension dwords are already available at this point in
// both routes. The final wait also publishes the other pending arguments.
inline reduction_indices emit_reduction_indices(const reduction_index_inputs& in,
    const reduction_index_registers& r, bool grouped) {
    using namespace index_detail;
    validate(in, r);
    writer w;
    if (grouped) announce_grouped_pools(w, in);
    banner(w, "Local Read Addresses");
    w.block("local read addresses: tile assignments a/b");
    read_lane_assignment(w, in, r, 0);
    read_lane_assignment(w, in, r, 1);
    read_offset(w, in, r, 0);
    read_offset(w, in, r, 1);
    w.block("local read addresses: declare addresses a");
    w.block("local read addresses: declare addresses b");
    for (unsigned i=0;i<2;++i) if (const auto base=in.layouts[i].base_bytes) {
        const auto out=named(r.read[i], 0, 1, true);
        w.op(i==0 ? " += LdsOffsetA (lower)" : " += LdsOffsetB (lower)",
            "v_add_co_u32", out, std::string_view("vcc"), hex(base), out);
    }
    w.blank();
    banner(w, "Local Write Addresses");
    write_assignment(w, in, r, 0);
    write_assignment(w, in, r, 1);
    for (unsigned i=0;i<2;++i)
        w.comment(std::string("lwaUnrollAssignment")+char('A'+i)+" = "+reg_string(r.unroll_copy[i]));
    write_offset(w, in, r, 0);
    write_offset(w, in, r, 1);
    grid_count(w, in, r);
    w.wait("wait for 60/0 bytes of kern args over preload");
    w.blank();
    return {std::move(w.assembly), r.read[0], r.read[1], r.write[0], r.write[1], r.tile_count[0], r.tile_count[1],
        r.lane_tile[0], r.lane_unroll[0], r.lane_tile[1], r.lane_unroll[1]};
}

} // namespace tensilelite::codegen

namespace tensilelite::app {

inline codegen::reduction_index_inputs k0_reduction_index_inputs(const codegen::kernel_entry_bindings& entry) {
    const auto sizes=entry.inline_payload.part(0);
    return {
        entry.serial, {"sgprSizesFree", codegen::make_scalar_register_operand(codegen::register_index{sizes.first}, codegen::register_count{3})},
        64, 16, {2, 2}, 4, 32,
        {{{"MT0", 32}, {"MT1", 32}}},
        {{{32, 4, 64, 512, 32, 32, 128, 8, 2, 0, true},
          {1, 128, 128, 16, 32, 32, 256, 32, 2, 2176, false}}},
        {{{6, 18}, {0, 0}}}, {0, 4},
    };
}

inline codegen::reduction_index_registers k0_reduction_index_registers() {
    using namespace codegen;
    return {
        {{{"vgprLocalReadAddrA", make_vector_register_operand(register_index{4})}, {"vgprLocalReadAddrB", make_vector_register_operand(register_index{5})}}},
        {{{"vgprLocalWriteAddrA", make_vector_register_operand(register_index{2})}, {"vgprLocalWriteAddrB", make_vector_register_operand(register_index{3})}}},
        {{{"sgprNumWorkGroups0", make_scalar_register_operand(register_index{14})}, {"sgprNumWorkGroups1", make_scalar_register_operand(register_index{15})}}},
        {make_vector_register_operand(register_index{6}), make_vector_register_operand(register_index{8})}, {make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{9})}, {make_vector_register_operand(register_index{10}), make_vector_register_operand(register_index{11})}, {make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{13}), make_vector_register_operand(register_index{14}), make_vector_register_operand(register_index{15})}, make_scalar_register_operand(register_index{16}),
    };
}

} // namespace tensilelite::app
