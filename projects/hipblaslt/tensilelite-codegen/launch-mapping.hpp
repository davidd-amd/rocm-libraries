// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

namespace tensilelite::codegen {

struct XccRemapInputs {
    RegisterName flattened,packed_wgm; // Single SGPRs. Remap overwrites flattened in place.
    Reg workgroup_count; // Read-only SGPR, launches may leave a short final XCC group.
    std::string_view skip,nonzero;
};

struct XccRemapRegisters {
    Reg log_width,cu_count,group_base,lane,scratch; // Distinct temporary SGPRs.
    Reg division; // Four consecutive VGPRs, aligned to a pair, for the f64 divides.
};

enum class UniformDivision { historical_f32, full_width_u32 };

struct GridInputs {
    RegisterName flattened,tiles_x,tiles_y,packed_gsu; // One SGPR per binding.
    UniformDivision arithmetic=UniformDivision::historical_f32;
};
struct GridDecodeRegisters {
    RegisterName raw_x,raw_y,batch; // Single SGPRs. raw_x aliases flattened; raw_y includes split.
    Reg scratch; // One SGPR for products and the quotient. Does not overlap masked_split_count.
    Reg division; // Two consecutive VGPRs for uniform division.
};

struct OrdinaryGridExit { std::string_view route_join; };
struct GroupedGridExit {
    RegisterName free_sizes; // Three or more SGPRs: M, N, batch extent, ... .
    std::string_view stop,continue_label;
};
using GridDecodeExit=std::variant<OrdinaryGridExit,GroupedGridExit>;

struct RawGrid {
    KernelAssembly instructions;
    RegisterName x,y,batch;
};

struct NormalizedTileY {
    // TL-09 has removed the split index. Construct this from the normalized binding.
    RegisterName binding;
};
struct WorkgroupMapInputs {
    RegisterName packed_wgm,tiles_x,tiles_y; // Distinct, read-only SGPRs.
    std::string_view positive,done;
};
struct WorkgroupMapRegisters {
    RegisterName mapped_x,mapped_y; // Single SGPRs. Alias raw X and normalized Y in place.
    Reg factor,block,blocks,partial,serial; // Distinct SGPR scratch roles.
    Reg division; // Four consecutive VGPRs, aligned to a pair. The divide restores full EXEC.
};
struct MappedTile {
    KernelAssembly instructions;
    RegisterName x,y,batch; // Same batch binding as RawGrid; mapping leaves it untouched.
};

namespace launch_detail {

using batch_detail::Writer;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::shape;
using batch_detail::no_overlap;
using batch_detail::operand;

constexpr std::string_view exec="exec";

inline auto operand(RegisterName value) { return named(value); }
inline auto operand(RegisterOffset value) { return named(value.base,value.offset); }

inline std::string describe(Reg reg) { return "s"+std::to_string(reg.first); }
inline std::string describe(RegisterName reg) { return "s["+std::string(reg.name)+"]"; }
inline std::string describe(RegisterOffset reg) {
    return "s["+std::string(reg.base.name)+(reg.offset ? "+"+std::to_string(reg.offset) : "")+"]";
}

inline void single_scalars(const auto& values) {
    for (auto reg:values) shape(reg,Bank::Scalar,1);
}

inline void require_labels(std::initializer_list<std::string_view> names) {
    for (auto p=names.begin();p!=names.end();++p)
        if (p->empty() || std::find(names.begin(),p,*p)!=p)
            throw std::invalid_argument("launch mapping labels must be nonempty and distinct");
}

// Grid decode retains K0's f32 reciprocal and u24 correction. Wider arithmetic is
// a separate reconciliation because replacing either changes the accepted bytes.
template<class Quotient,class Numerator,class Divisor>
inline void grid_quotient(Writer& w,Quotient dst,Numerator numerator,Divisor divisor,Reg tmp,
    std::optional<RegisterOffset> remainder=std::nullopt,
    UniformDivision arithmetic=UniformDivision::historical_f32) {
    const auto q=tmp.part(0), t=tmp.part(1);
    const auto n=operand(numerator),d=operand(divisor);
    const auto comment=describe(dst)+" = "+describe(numerator)+" / "+describe(divisor);
    if (arithmetic==UniformDivision::full_width_u32) {
        // The product writer uses the LLVM unsigned division expansion. The
        // scale leaves headroom for a 1-ulp reciprocal and the independent
        // move supplies its wait state on gfx950.
        constexpr std::string_view refine="refine 2^32 / divisor";
        w.op(comment,"v_cvt_f32_u32",q,d);
        w.op(comment,"v_rcp_iflag_f32",q,q);
        w.op("2^32 - 512","v_mov_b32",t,hex(0x4f7ffffe));
        w.op("2^32 / divisor","v_mul_f32",q,t,q);
        w.op(comment,"v_cvt_u32_f32",q,q);
        w.op(std::string(refine),"v_mul_lo_u32",t,q,d);
        w.op(std::string(refine),"v_sub_u32",t,0,t);
        w.op(std::string(refine),"v_mul_hi_u32",t,q,t);
        w.op(std::string(refine),"v_add_u32",q,q,t);
        w.op(comment,"v_mul_hi_u32",q,n,q);
        w.op(comment,"v_mul_lo_u32",t,q,d);
        w.op(remainder ? describe(*remainder)+" = "+describe(numerator)+" % "+describe(divisor) : comment,
            "v_sub_u32",t,n,t);
        for (unsigned correction=0;correction<2;++correction) {
            w.op("remainder >= divisor?","v_cmpx_ge_u32",exec,t,d);
            w.op("quotient + 1","v_add_u32",q,1,q);
            w.op("remainder - divisor","v_sub_u32",t,t,d);
            w.op("Reset exec","s_mov_b64",exec,-1);
        }
        w.op("quotient","v_readfirstlane_b32",operand(dst),q);
        if (remainder) w.op("remainder","v_readfirstlane_b32",operand(*remainder),t);
        return;
    }
    w.op(comment,"v_cvt_f32_u32",q,d);
    w.op(comment,"v_rcp_iflag_f32",q,q);
    w.op(comment,"v_cvt_f32_u32",t,n);
    w.op(comment,"v_mul_f32",q,q,t);
    w.op(comment,"v_cvt_u32_f32",q,q);
    w.op(comment,"v_mul_u32_u24",t,q,d);
    w.op(comment,"v_sub_u32",t,n,t);
    w.op(comment,"v_cmpx_eq_u32",exec,t,d);
    w.op(comment,"v_add_u32",q,1,q);
    if (remainder) w.op(describe(*remainder)+" = "+describe(numerator)+" % "+describe(divisor),"v_mov_b32",t,0);
    w.op("Reset exec","s_mov_b64",exec,-1);
    w.op("overflow happened in remainder","v_cmpx_gt_u32",exec,t,d);
    w.op("quotient - 1","v_sub_u32",q,q,1);
    if (remainder) {
        w.op("re-calculate remainder","v_mul_u32_u24",t,q,d);
        w.op("re-calculate remainder","v_sub_u32",t,n,t);
    }
    w.op("Reset exec","s_mov_b64",exec,-1);
    w.op("quotient","v_readfirstlane_b32",operand(dst),q);
    if (remainder) w.op("remainder","v_readfirstlane_b32",operand(*remainder),t);
}

// XCC and WGM share the f64 reciprocal, fixup and optional remainder.
// These scalar inputs are uniform across the wave, and EXEC is full at entry.
template<class Dest,class Numerator>
inline void divide_f64(Writer& w,Dest dest,Numerator numerator,Reg divisor,Reg tmp,
    std::optional<batch_detail::StyledOperand> remainder=std::nullopt) {
    const auto q=tmp.part(0),product=tmp.part(1),r=tmp.part(2);
    const auto qpair=v(q.first,2),rpair=v(r.first,2);
    const auto n=operand(numerator);
    const auto comment=describe(dest)+" = "+describe(numerator)+" / "+describe(divisor);
    w.op(comment,"v_cvt_f64_u32",qpair,divisor);
    w.op(comment,"v_rcp_f64",qpair,qpair);
    w.op(comment,"v_cvt_f64_u32",rpair,n);
    w.op(comment,"v_mul_f64",qpair,qpair,rpair);
    w.op(comment,"v_cvt_u32_f64",q,qpair);
    w.op(comment,"v_mul_lo_u32",product,q,divisor);
    w.op(comment,"v_sub_u32",r,n,product);
    w.op(comment,"v_cmpx_ge_u32",exec,r,divisor);
    w.op(comment,"v_add_u32",q,q,1);
    w.op("Reset exec","s_mov_b64",exec,-1);
    if (remainder) {
        w.op(comment,"v_mul_lo_u32",product,q,divisor);
        w.op(comment,"v_sub_u32",r,n,product);
    }
    w.op("quotient","v_readfirstlane_b32",operand(dest),q);
    if (remainder) w.op("remainder","v_readfirstlane_b32",*remainder,r);
}

inline void map_axis(Writer& w,RegisterName inner,RegisterName outer,RegisterName inner_tiles,
    RegisterName outer_tiles,const WorkgroupMapRegisters& r,bool positive) {
    const auto i=named(inner),o=named(outer),ti=named(inner_tiles),to=named(outer_tiles);
    const auto factor=r.factor,block=r.block,blocks=r.blocks,partial=r.partial;
    const auto serial=r.serial,division=r.division;
    const auto axis=positive ? "1" : "0";
    const auto group="WorkGroup"+std::string(axis);
    divide_f64(w,block,outer,factor,division);
    w.op("quotient * non-magic divisor","s_mul_i32",serial,block,factor);
    w.op(group+"=remainder","s_sub_u32",serial,o,serial);
    const auto block_size="(wg1 % WGM)*NumWorkGroups"+std::string(positive ? "0" : "1");
    w.op(block_size,"s_mul_i32",serial,serial,ti);
    w.op("wgSerial = wg0 + "+block_size,"s_add_u32",serial,serial,i);
    divide_f64(w,blocks,outer_tiles,factor,division);
    w.op("quotient * non-magic divisor","s_mul_i32",partial,factor,blocks);
    w.op("NumWorkGroups"+std::string(axis)+"=remainder","s_sub_u32",partial,to,partial);
    w.op("remainder == 0 ?","s_cmp_eq_u32",partial,0);
    w.op("remainder = WGM if remainder == 0","s_cmov_b32",partial,factor);
    w.op("blockId >= numFullBlocks ?","s_cmp_ge_u32",block,blocks);
    w.op("","s_cselect_b32",blocks,partial,factor);

    divide_f64(w,inner,serial,blocks,division,o);
    w.op("quotient * non-magic divisor","s_mul_i32",o,i,blocks);
    w.op(group+"=remainder","s_sub_u32",o,serial,o);
    w.op("blockId * WGM","s_mul_i32",block,block,factor);
    w.op("wg1 += blockId * WGM","s_add_u32",o,o,block);
}

} // namespace launch_detail

inline KernelAssembly emit_xcc_remap(const XccRemapInputs& in,const XccRemapRegisters& r) {
    using namespace launch_detail;
    const std::array scratch{r.log_width,r.cu_count,r.group_base,r.lane,r.scratch};
    const std::array live{in.flattened.range,in.packed_wgm.range,in.workgroup_count};
    single_scalars(live);
    single_scalars(scratch);
    no_overlap(live,std::array<Reg,0>{});
    no_overlap(scratch,live);
    shape(r.division,Bank::Vector,4,2);
    require_labels({in.skip,in.nonzero});
    Writer w;
    const auto wg=named(in.flattened),setting=named(in.packed_wgm);
    const auto count=in.workgroup_count,log=r.log_width,cu=r.cu_count;
    const auto base=r.group_base,lane=r.lane,t=r.scratch;
    w.comment("remap workgroup to XCCs");
    w.op("Get WGMXCC","s_lshr_b32",log,setting,hex(16));
    w.op("Get log(WGMXCC)","s_ff1_i32_b32",log,log);
    w.op("Get CU_Count","s_lshr_b32",cu,setting,hex(22));
    w.comment("remap WGs if WGMXCC > 1 ( log(WGMXCC) > 0 )");
    w.op("","s_cmp_gt_i32",log,0);
    w.branch("s_cbranch_scc0",in.skip);
    w.comment("only remap WGs in the range");
    w.op("","s_lshr_b32",base,count,log);
    w.op("","s_lshl_b32",base,base,log);
    w.op("","s_cmp_ge_u32",wg,base);
    w.branch("s_cbranch_scc1",in.skip);
    w.op("CU_Count == 0 ?","s_cmp_eq_u32",cu,0);
    w.branch("s_cbranch_scc0",in.nonzero);
    w.op("","s_lshr_b32",base,wg,log);
    w.op("","s_bfm_b32",lane,log,0);
    w.op("","s_and_b32",lane,wg,lane);
    w.op("","s_lshr_b32",t,count,log);
    w.op("","s_mul_i32",lane,lane,t);
    w.op("","s_add_u32",wg,base,lane);
    w.branch("s_branch",in.skip);
    w.label(in.nonzero);
    w.comment("temp0 = (wg//CU_Count)*CU_Count");
    divide_f64(w,base,in.flattened,cu,r.division,operand(lane));
    w.op("","s_mul_i32",base,base,cu);
    w.comment("temp1 = (wg%CU_Count)//WGMXCC");
    w.op("","s_lshr_b32",lane,lane,log);
    w.comment("temp0 = temp0 + temp1");
    w.op("","s_add_u32",base,base,lane);
    w.comment("temp1 = (wg%WGMXCC) * ((WGs - (WGs//CU_Count) * CU_Count) if (wg > (WGs//CU_Count) * CU_Count) else CU_Count)//WGMXCC");
    divide_f64(w,lane,count,cu,r.division);
    w.op("","s_mul_i32",lane,lane,cu);
    w.op("","s_sub_u32",t,count,lane);
    w.op("","s_cmp_gt_u32",wg,lane);
    w.op("","s_cselect_b32",lane,t,cu);
    w.op("","s_lshr_b32",lane,lane,log);
    w.op("","s_bfm_b32",t,log,0);
    w.op("","s_and_b32",t,wg,t);
    w.op("","s_mul_i32",lane,lane,t);
    w.comment("WorkGroup0 = temp0 + temp1");
    w.op("","s_add_u32",wg,base,lane);
    w.label(in.skip,"skip WGMXCC if no enough WGs to remap");
    return std::move(w.assembly);
}

inline RawGrid emit_grid_decode(const GridInputs& in,Reg masked_split_count,
    const GridDecodeRegisters& r,const GridDecodeExit& exit) {
    using namespace launch_detail;
    const std::array live{in.tiles_x.range,in.tiles_y.range,in.packed_gsu.range};
    const std::array written{r.raw_x.range,r.raw_y.range,r.batch.range,r.scratch,masked_split_count};
    single_scalars(live);
    single_scalars(written);
    shape(in.flattened.range,Bank::Scalar,1);
    shape(r.division,Bank::Vector,2);
    no_overlap(written,live);
    if (in.flattened.range.first!=r.raw_x.range.first)
        throw std::invalid_argument("grid decode raw X must replace flattened workgroup in place");
    if (const auto* group=std::get_if<GroupedGridExit>(&exit)) {
        group->free_sizes.range.validate();
        if (group->free_sizes.range.bank!=Bank::Scalar || group->free_sizes.range.width<3)
            throw std::invalid_argument("grouped grid requires the free-size SGPR range");
        no_overlap(written,std::array{group->free_sizes.range});
        require_labels({group->stop,group->continue_label});
    } else require_labels({std::get<OrdinaryGridExit>(exit).route_join});

    Writer w;
    const auto x=named(r.raw_x),y=named(r.raw_y),batch=named(r.batch);
    const auto tx=named(in.tiles_x),ty=named(in.tiles_y);
    const auto t=r.scratch;
    w.comment("remap wg from 1D(idxWG012) to 3D(wg2,wg1,wg0)");
    w.comment("wg2 = idxWG012 * smallMagicNumber(1/(numWG0*numWG1))");
    w.op("","s_mul_i32",t,tx,ty);
    w.op("Restore GSU","s_and_b32",masked_split_count,named(in.packed_gsu),hex(0xfff));
    w.op("","s_mul_i32",t,t,masked_split_count);
    grid_quotient(w,t,in.flattened,t,r.division,std::nullopt,in.arithmetic);
    w.op("","s_mov_b32",batch,t);
    w.comment("idxWG01 = idxWG012 - wg2 * numWG0 * numWG1");
    w.op("","s_mul_i32",t,ty,tx);
    w.op("","s_mul_i32",t,t,batch);
    w.op("","s_mul_i32",t,t,masked_split_count);
    w.op("","s_sub_u32",x,named(in.flattened),t);
    w.comment("wg1 = idxWG01 * smallMagicNumber(1/numWG0)");
    grid_quotient(w,t,r.raw_x,in.tiles_x,r.division,std::nullopt,in.arithmetic);
    w.op("","s_mov_b32",y,t);
    w.comment("wg0 = idxWG01 - wg1 * numWG0");
    w.op("","s_mul_i32",t,y,tx);
    w.op("","s_sub_u32",x,x,t);
    if (const auto* group=std::get_if<GroupedGridExit>(&exit)) {
        w.block("Early stop if wg exceed");
        w.op("","s_cmp_ge_u32",batch,named(group->free_sizes,2));
        w.branch("s_cbranch_scc0",group->continue_label);
        w.label(group->stop);
        w.op("","s_endpgm");
        w.label(group->continue_label);
        w.blank();
    } else w.branch("s_branch",std::get<OrdinaryGridExit>(exit).route_join);
    return {std::move(w.assembly),r.raw_x,r.raw_y,r.batch};
}

inline MappedTile emit_workgroup_mapping(RegisterName raw_x,NormalizedTileY normalized_y,RegisterName batch,
    const WorkgroupMapInputs& in,const WorkgroupMapRegisters& r) {
    using namespace launch_detail;
    const std::array live{raw_x.range,normalized_y.binding.range,batch.range,
        in.packed_wgm.range,in.tiles_x.range,in.tiles_y.range};
    const std::array scratch{r.factor,r.block,r.blocks,r.partial,r.serial};
    single_scalars(live);
    single_scalars(scratch);
    single_scalars(std::array{r.mapped_x.range,r.mapped_y.range});
    no_overlap(live,std::array<Reg,0>{});
    no_overlap(scratch,live);
    shape(r.division,Bank::Vector,4,2);
    if (raw_x.range.first!=r.mapped_x.range.first || normalized_y.binding.range.first!=r.mapped_y.range.first)
        throw std::invalid_argument("WGM coordinates must map in place");
    require_labels({in.positive,in.done});

    Writer w;
    const auto factor=r.factor;
    w.comment("WGM Calculation");
    w.op("Restore WGM","s_mov_b32",factor,named(in.packed_wgm));
    w.op("Restore WGM","s_sext_i32_i16",factor,factor);
    w.op("WGM > 1 ?","s_cmp_gt_i32",factor,1);
    w.op("branch if WGM > 1","s_cbranch_scc1",in.positive);
    w.op("WGM >= 0 ?","s_cmp_ge_i32",factor,0);
    w.op("branch if WGM >= 0","s_cbranch_scc1",in.done);
    w.op("abs(WGM)","s_abs_i32",factor,factor);
    map_axis(w,r.mapped_y,r.mapped_x,in.tiles_y,in.tiles_x,r,false);
    w.branch("s_branch",in.done);
    w.label(in.positive);
    w.op("WGM","s_mov_b32",factor,factor);
    map_axis(w,r.mapped_x,r.mapped_y,in.tiles_x,in.tiles_y,r,true);
    w.label(in.done);
    w.blank();
    return {std::move(w.assembly),r.mapped_x,r.mapped_y,batch};
}

} // namespace tensilelite::codegen
