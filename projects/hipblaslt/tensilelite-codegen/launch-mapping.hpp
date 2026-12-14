// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

namespace tensilelite::codegen {

struct xcc_remap_inputs {
    register_name flattened, packed_wgm; // Single SGPRs. Remap overwrites flattened in place.
    register_operand workgroup_count; // Read-only SGPR, launches may leave a short final XCC group.
    std::string_view skip, nonzero;
};

struct xcc_remap_registers {
    register_operand log_width, cu_count, group_base, lane, scratch; // Distinct temporary SGPRs.
    register_operand division; // Four consecutive VGPRs, aligned to a pair, for the f64 divides.
};

enum class uniform_division { historical_f32, full_width_u32 };

struct grid_inputs {
    register_name flattened, tiles_x, tiles_y, packed_gsu; // One SGPR per binding.
    uniform_division arithmetic=uniform_division::historical_f32;
};
struct grid_decode_registers {
    register_name raw_x, raw_y, batch; // Single SGPRs. raw_x aliases flattened; raw_y includes split.
    register_operand scratch; // One SGPR for products and the quotient. Does not overlap masked_split_count.
    register_operand division; // Two consecutive VGPRs for uniform division.
};

struct ordinary_grid_exit { std::string_view route_join; };
struct grouped_grid_exit {
    register_name free_sizes; // Three or more SGPRs: M, N, batch extent, ... .
    std::string_view stop, continue_label;
};
using grid_decode_exit=std::variant<ordinary_grid_exit, grouped_grid_exit>;

struct raw_grid {
    kernel_assembly instructions;
    register_name x, y, batch;
};

struct normalized_tile_y {
    // TL-09 has removed the split index. Construct this from the normalized binding.
    register_name binding;
};
struct workgroup_map_inputs {
    register_name packed_wgm, tiles_x, tiles_y; // Distinct, read-only SGPRs.
    std::string_view positive, done;
};
struct workgroup_map_registers {
    register_name mapped_x, mapped_y; // Single SGPRs. Alias raw X and normalized Y in place.
    register_operand factor, block, blocks, partial, serial; // Distinct SGPR scratch roles.
    register_operand division; // Four consecutive VGPRs, aligned to a pair. The divide restores full EXEC.
};
struct mapped_tile {
    kernel_assembly instructions;
    register_name x, y, batch; // Same batch binding as RawGrid; mapping leaves it untouched.
};

namespace launch_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::shape;
using batch_detail::no_overlap;
using batch_detail::operand;

constexpr std::string_view exec="exec";

inline auto operand(register_name value) { return named(value); }
inline auto operand(register_offset value) { return named(value.base, value.offset); }

inline std::string describe(register_operand reg) { return "s"+std::to_string(reg.first); }
inline std::string describe(register_name reg) { return "s["+std::string(reg.name)+"]"; }
inline std::string describe(register_offset reg) {
    return "s["+std::string(reg.base.name)+(reg.offset ? "+"+std::to_string(reg.offset) : "")+"]";
}

inline void single_scalars(const auto& values) {
    for (auto reg:values) shape(reg, operand_bank::scalar, 1);
}

inline void require_labels(std::initializer_list<std::string_view> names) {
    for (auto p=names.begin();p!=names.end();++p)
        if (p->empty() || std::find(names.begin(), p, *p)!=p)
            throw std::invalid_argument("launch mapping labels must be nonempty and distinct");
}

// Grid decode retains K0's f32 reciprocal and u24 correction. Wider arithmetic is
// a separate reconciliation because replacing either changes the accepted bytes.
template<class quotient, class numerator_type, class divisor_type>
inline void grid_quotient(writer& w, quotient dst, numerator_type numerator, divisor_type divisor, register_operand tmp,
    std::optional<register_offset> remainder=std::nullopt,
    uniform_division arithmetic=uniform_division::historical_f32) {
    const auto q=tmp.part(0), t=tmp.part(1);
    const auto n=operand(numerator), d=operand(divisor);
    const auto comment=describe(dst)+" = "+describe(numerator)+" / "+describe(divisor);
    if (arithmetic==uniform_division::full_width_u32) {
        // The product writer uses the LLVM unsigned division expansion. The
        // scale leaves headroom for a 1-ulp reciprocal and the independent
        // move supplies its wait state on gfx950.
        constexpr std::string_view refine="refine 2^32 / divisor";
        w.op(comment, "v_cvt_f32_u32", q, d);
        w.op(comment, "v_rcp_iflag_f32", q, q);
        w.op("2^32 - 512", "v_mov_b32", t, hex(0x4f7ffffe));
        w.op("2^32 / divisor", "v_mul_f32", q, t, q);
        w.op(comment, "v_cvt_u32_f32", q, q);
        w.op(std::string(refine), "v_mul_lo_u32", t, q, d);
        w.op(std::string(refine), "v_sub_u32", t, 0, t);
        w.op(std::string(refine), "v_mul_hi_u32", t, q, t);
        w.op(std::string(refine), "v_add_u32", q, q, t);
        w.op(comment, "v_mul_hi_u32", q, n, q);
        w.op(comment, "v_mul_lo_u32", t, q, d);
        w.op(remainder ? describe(*remainder)+" = "+describe(numerator)+" % "+describe(divisor) : comment,
            "v_sub_u32", t, n, t);
        for (unsigned correction=0;correction<2;++correction) {
            w.op("remainder >= divisor?", "v_cmpx_ge_u32", exec, t, d);
            w.op("quotient + 1", "v_add_u32", q, 1, q);
            w.op("remainder - divisor", "v_sub_u32", t, t, d);
            w.op("Reset exec", "s_mov_b64", exec, -1);
        }
        w.op("quotient", "v_readfirstlane_b32", operand(dst), q);
        if (remainder) w.op("remainder", "v_readfirstlane_b32", operand(*remainder), t);
        return;
    }
    w.op(comment, "v_cvt_f32_u32", q, d);
    w.op(comment, "v_rcp_iflag_f32", q, q);
    w.op(comment, "v_cvt_f32_u32", t, n);
    w.op(comment, "v_mul_f32", q, q, t);
    w.op(comment, "v_cvt_u32_f32", q, q);
    w.op(comment, "v_mul_u32_u24", t, q, d);
    w.op(comment, "v_sub_u32", t, n, t);
    w.op(comment, "v_cmpx_eq_u32", exec, t, d);
    w.op(comment, "v_add_u32", q, 1, q);
    if (remainder) w.op(describe(*remainder)+" = "+describe(numerator)+" % "+describe(divisor), "v_mov_b32", t, 0);
    w.op("Reset exec", "s_mov_b64", exec, -1);
    w.op("overflow happened in remainder", "v_cmpx_gt_u32", exec, t, d);
    w.op("quotient - 1", "v_sub_u32", q, q, 1);
    if (remainder) {
        w.op("re-calculate remainder", "v_mul_u32_u24", t, q, d);
        w.op("re-calculate remainder", "v_sub_u32", t, n, t);
    }
    w.op("Reset exec", "s_mov_b64", exec, -1);
    w.op("quotient", "v_readfirstlane_b32", operand(dst), q);
    if (remainder) w.op("remainder", "v_readfirstlane_b32", operand(*remainder), t);
}

// XCC and WGM share the f64 reciprocal, fixup and optional remainder.
// These scalar inputs are uniform across the wave, and EXEC is full at entry.
template<class destination_type, class numerator_type>
inline void divide_f64(writer& w, destination_type dest, numerator_type numerator, register_operand divisor, register_operand tmp,
    std::optional<batch_detail::styled_operand> remainder=std::nullopt) {
    const auto q=tmp.part(0), product=tmp.part(1), r=tmp.part(2);
    const auto qpair=make_vector_register_operand(register_index{q.first}, register_count{2}), rpair=make_vector_register_operand(register_index{r.first}, register_count{2});
    const auto n=operand(numerator);
    const auto comment=describe(dest)+" = "+describe(numerator)+" / "+describe(divisor);
    w.op(comment, "v_cvt_f64_u32", qpair, divisor);
    w.op(comment, "v_rcp_f64", qpair, qpair);
    w.op(comment, "v_cvt_f64_u32", rpair, n);
    w.op(comment, "v_mul_f64", qpair, qpair, rpair);
    w.op(comment, "v_cvt_u32_f64", q, qpair);
    w.op(comment, "v_mul_lo_u32", product, q, divisor);
    w.op(comment, "v_sub_u32", r, n, product);
    w.op(comment, "v_cmpx_ge_u32", exec, r, divisor);
    w.op(comment, "v_add_u32", q, q, 1);
    w.op("Reset exec", "s_mov_b64", exec, -1);
    if (remainder) {
        w.op(comment, "v_mul_lo_u32", product, q, divisor);
        w.op(comment, "v_sub_u32", r, n, product);
    }
    w.op("quotient", "v_readfirstlane_b32", operand(dest), q);
    if (remainder) w.op("remainder", "v_readfirstlane_b32", *remainder, r);
}

inline void map_axis(writer& w, register_name inner, register_name outer, register_name inner_tiles,
    register_name outer_tiles, const workgroup_map_registers& r, bool positive) {
    const auto i=named(inner), o=named(outer), ti=named(inner_tiles), to=named(outer_tiles);
    const auto factor=r.factor, block=r.block, blocks=r.blocks, partial=r.partial;
    const auto serial=r.serial, division=r.division;
    const auto axis=positive ? "1" : "0";
    const auto group="WorkGroup"+std::string(axis);
    divide_f64(w, block, outer, factor, division);
    w.op("quotient * non-magic divisor", "s_mul_i32", serial, block, factor);
    w.op(group+"=remainder", "s_sub_u32", serial, o, serial);
    const auto block_size="(wg1 % WGM)*NumWorkGroups"+std::string(positive ? "0" : "1");
    w.op(block_size, "s_mul_i32", serial, serial, ti);
    w.op("wgSerial = wg0 + "+block_size, "s_add_u32", serial, serial, i);
    divide_f64(w, blocks, outer_tiles, factor, division);
    w.op("quotient * non-magic divisor", "s_mul_i32", partial, factor, blocks);
    w.op("NumWorkGroups"+std::string(axis)+"=remainder", "s_sub_u32", partial, to, partial);
    w.op("remainder == 0 ?", "s_cmp_eq_u32", partial, 0);
    w.op("remainder = WGM if remainder == 0", "s_cmov_b32", partial, factor);
    w.op("blockId >= numFullBlocks ?", "s_cmp_ge_u32", block, blocks);
    w.op("", "s_cselect_b32", blocks, partial, factor);

    divide_f64(w, inner, serial, blocks, division, o);
    w.op("quotient * non-magic divisor", "s_mul_i32", o, i, blocks);
    w.op(group+"=remainder", "s_sub_u32", o, serial, o);
    w.op("blockId * WGM", "s_mul_i32", block, block, factor);
    w.op("wg1 += blockId * WGM", "s_add_u32", o, o, block);
}

} // namespace launch_detail

inline kernel_assembly emit_xcc_remap(const xcc_remap_inputs& in, const xcc_remap_registers& r) {
    using namespace launch_detail;
    const std::array scratch{r.log_width, r.cu_count, r.group_base, r.lane, r.scratch};
    const std::array live{in.flattened.range, in.packed_wgm.range, in.workgroup_count};
    single_scalars(live);
    single_scalars(scratch);
    no_overlap(live, std::array<register_operand, 0>{});
    no_overlap(scratch, live);
    shape(r.division, operand_bank::vector, 4, 2);
    require_labels({in.skip, in.nonzero});
    writer w;
    const auto wg=named(in.flattened), setting=named(in.packed_wgm);
    const auto count=in.workgroup_count, log=r.log_width, cu=r.cu_count;
    const auto base=r.group_base, lane=r.lane, t=r.scratch;
    w.comment("remap workgroup to XCCs");
    w.op("Get WGMXCC", "s_lshr_b32", log, setting, hex(16));
    w.op("Get log(WGMXCC)", "s_ff1_i32_b32", log, log);
    w.op("Get CU_Count", "s_lshr_b32", cu, setting, hex(22));
    w.comment("remap WGs if WGMXCC > 1 ( log(WGMXCC) > 0 )");
    w.op("", "s_cmp_gt_i32", log, 0);
    w.branch("s_cbranch_scc0", in.skip);
    w.comment("only remap WGs in the range");
    w.op("", "s_lshr_b32", base, count, log);
    w.op("", "s_lshl_b32", base, base, log);
    w.op("", "s_cmp_ge_u32", wg, base);
    w.branch("s_cbranch_scc1", in.skip);
    w.op("CU_Count == 0 ?", "s_cmp_eq_u32", cu, 0);
    w.branch("s_cbranch_scc0", in.nonzero);
    w.op("", "s_lshr_b32", base, wg, log);
    w.op("", "s_bfm_b32", lane, log, 0);
    w.op("", "s_and_b32", lane, wg, lane);
    w.op("", "s_lshr_b32", t, count, log);
    w.op("", "s_mul_i32", lane, lane, t);
    w.op("", "s_add_u32", wg, base, lane);
    w.branch("s_branch", in.skip);
    w.label(in.nonzero);
    w.comment("temp0 = (wg//CU_Count)*CU_Count");
    divide_f64(w, base, in.flattened, cu, r.division, operand(lane));
    w.op("", "s_mul_i32", base, base, cu);
    w.comment("temp1 = (wg%CU_Count)//WGMXCC");
    w.op("", "s_lshr_b32", lane, lane, log);
    w.comment("temp0 = temp0 + temp1");
    w.op("", "s_add_u32", base, base, lane);
    w.comment("temp1 = (wg%WGMXCC) * ((WGs - (WGs//CU_Count) * CU_Count) if (wg > (WGs//CU_Count) * CU_Count) else CU_Count)//WGMXCC");
    divide_f64(w, lane, count, cu, r.division);
    w.op("", "s_mul_i32", lane, lane, cu);
    w.op("", "s_sub_u32", t, count, lane);
    w.op("", "s_cmp_gt_u32", wg, lane);
    w.op("", "s_cselect_b32", lane, t, cu);
    w.op("", "s_lshr_b32", lane, lane, log);
    w.op("", "s_bfm_b32", t, log, 0);
    w.op("", "s_and_b32", t, wg, t);
    w.op("", "s_mul_i32", lane, lane, t);
    w.comment("WorkGroup0 = temp0 + temp1");
    w.op("", "s_add_u32", wg, base, lane);
    w.label(in.skip, "skip WGMXCC if no enough WGs to remap");
    return std::move(w.assembly);
}

inline raw_grid emit_grid_decode(const grid_inputs& in, register_operand masked_split_count,
    const grid_decode_registers& r, const grid_decode_exit& exit) {
    using namespace launch_detail;
    const std::array live{in.tiles_x.range, in.tiles_y.range, in.packed_gsu.range};
    const std::array written{r.raw_x.range, r.raw_y.range, r.batch.range, r.scratch, masked_split_count};
    single_scalars(live);
    single_scalars(written);
    shape(in.flattened.range, operand_bank::scalar, 1);
    shape(r.division, operand_bank::vector, 2);
    no_overlap(written, live);
    if (in.flattened.range.first!=r.raw_x.range.first)
        throw std::invalid_argument("grid decode raw X must replace flattened workgroup in place");
    if (const auto* group=std::get_if<grouped_grid_exit>(&exit)) {
        group->free_sizes.range.validate();
        if (group->free_sizes.range.bank!=operand_bank::scalar || group->free_sizes.range.width<3)
            throw std::invalid_argument("grouped grid requires the free-size SGPR range");
        no_overlap(written, std::array{group->free_sizes.range});
        require_labels({group->stop, group->continue_label});
    } else require_labels({std::get<ordinary_grid_exit>(exit).route_join});

    writer w;
    const auto x=named(r.raw_x), y=named(r.raw_y), batch=named(r.batch);
    const auto tx=named(in.tiles_x), ty=named(in.tiles_y);
    const auto t=r.scratch;
    w.comment("remap wg from 1D(idxWG012) to 3D(wg2,wg1,wg0)");
    w.comment("wg2 = idxWG012 * smallMagicNumber(1/(numWG0*numWG1))");
    w.op("", "s_mul_i32", t, tx, ty);
    w.op("Restore GSU", "s_and_b32", masked_split_count, named(in.packed_gsu), hex(0xfff));
    w.op("", "s_mul_i32", t, t, masked_split_count);
    grid_quotient(w, t, in.flattened, t, r.division, std::nullopt, in.arithmetic);
    w.op("", "s_mov_b32", batch, t);
    w.comment("idxWG01 = idxWG012 - wg2 * numWG0 * numWG1");
    w.op("", "s_mul_i32", t, ty, tx);
    w.op("", "s_mul_i32", t, t, batch);
    w.op("", "s_mul_i32", t, t, masked_split_count);
    w.op("", "s_sub_u32", x, named(in.flattened), t);
    w.comment("wg1 = idxWG01 * smallMagicNumber(1/numWG0)");
    grid_quotient(w, t, r.raw_x, in.tiles_x, r.division, std::nullopt, in.arithmetic);
    w.op("", "s_mov_b32", y, t);
    w.comment("wg0 = idxWG01 - wg1 * numWG0");
    w.op("", "s_mul_i32", t, y, tx);
    w.op("", "s_sub_u32", x, x, t);
    if (const auto* group=std::get_if<grouped_grid_exit>(&exit)) {
        w.block("Early stop if wg exceed");
        w.op("", "s_cmp_ge_u32", batch, named(group->free_sizes, 2));
        w.branch("s_cbranch_scc0", group->continue_label);
        w.label(group->stop);
        w.op("", "s_endpgm");
        w.label(group->continue_label);
        w.blank();
    } else w.branch("s_branch", std::get<ordinary_grid_exit>(exit).route_join);
    return {std::move(w.assembly), r.raw_x, r.raw_y, r.batch};
}

inline mapped_tile emit_workgroup_mapping(register_name raw_x, normalized_tile_y normalized_y, register_name batch,
    const workgroup_map_inputs& in, const workgroup_map_registers& r) {
    using namespace launch_detail;
    const std::array live{raw_x.range, normalized_y.binding.range, batch.range,
        in.packed_wgm.range, in.tiles_x.range, in.tiles_y.range};
    const std::array scratch{r.factor, r.block, r.blocks, r.partial, r.serial};
    single_scalars(live);
    single_scalars(scratch);
    single_scalars(std::array{r.mapped_x.range, r.mapped_y.range});
    no_overlap(live, std::array<register_operand, 0>{});
    no_overlap(scratch, live);
    shape(r.division, operand_bank::vector, 4, 2);
    if (raw_x.range.first!=r.mapped_x.range.first || normalized_y.binding.range.first!=r.mapped_y.range.first)
        throw std::invalid_argument("WGM coordinates must map in place");
    require_labels({in.positive, in.done});

    writer w;
    const auto factor=r.factor;
    w.comment("WGM Calculation");
    w.op("Restore WGM", "s_mov_b32", factor, named(in.packed_wgm));
    w.op("Restore WGM", "s_sext_i32_i16", factor, factor);
    w.op("WGM > 1 ?", "s_cmp_gt_i32", factor, 1);
    w.op("branch if WGM > 1", "s_cbranch_scc1", in.positive);
    w.op("WGM >= 0 ?", "s_cmp_ge_i32", factor, 0);
    w.op("branch if WGM >= 0", "s_cbranch_scc1", in.done);
    w.op("abs(WGM)", "s_abs_i32", factor, factor);
    map_axis(w, r.mapped_y, r.mapped_x, in.tiles_y, in.tiles_x, r, false);
    w.branch("s_branch", in.done);
    w.label(in.positive);
    w.op("WGM", "s_mov_b32", factor, factor);
    map_axis(w, r.mapped_x, r.mapped_y, in.tiles_x, in.tiles_y, r, true);
    w.label(in.done);
    w.blank();
    return {std::move(w.assembly), r.mapped_x, r.mapped_y, batch};
}

} // namespace tensilelite::codegen
