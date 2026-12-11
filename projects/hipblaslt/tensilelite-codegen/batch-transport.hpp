// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch.hpp"
#include "grouped-arguments.hpp"

#include <utility>

namespace tensilelite::codegen {

struct BatchReadLabels { std::string_view strided, done; };
struct BatchStoreLabels {
    std::string_view route_check, regular_init, pointer_init, init_done;
    std::string_view strided, pointer, done;
};
struct BatchTensorNames { std::string_view address, leading_stride, batch_stride; };

struct BatchAddressInputs {
    RegisterName arg_type, gsu, mapped_x, mapped_y, batch_index;
    std::array<std::string_view,3> extent_aliases;
    std::string_view reduction_guard_alias, skip_prepad;
    std::array<BatchTensorNames,4> tensors; // A, B, C, D.
    std::array<BatchReadLabels,2> read_labels;
    std::array<BatchStoreLabels,2> store_labels; // C, D.
    std::array<SymbolicInteger,2> unit_strides;
    SymbolicInteger macro_tile_y, buffer_limit, buffer_oob, srd_control;
    unsigned macro_tile_x;
    std::array<unsigned,2> prepad_bytes;
    unsigned input_element_shift;
    std::array<unsigned,2> scalar_offset_steps;
    bool pointer_array_without_offsets=false;
    std::array<unsigned,2> tile_step{}, edge_margin{};
    SplitEncoding store_init_split_encoding=SplitEncoding::Version2;
    ArgumentTypeBits argument_type_bits=ArgumentTypeBits::tdm_wave_id;
};

struct BatchVectorReadCoordinates {
    Reg tile,unroll; // Tile VGPR range and one unroll VGPR.
};

inline constexpr bool scalar_read_offset_width(unsigned width) {
    return width==3 || width==7;
}

struct BatchReadRegisters {
    // Descriptor/limit are scalar ranges of four/two dwords. The lane
    // offset is one VGPR plus one scalar offset for each additional read,
    // or a per-load VGPR range for vector addressing.
    RegisterName descriptor, shadow_limit, lane_offset, scalar_offsets;
    Reg lane_tile, lane_unroll; // Single VGPR inputs from the tile setup.
    std::optional<BatchVectorReadCoordinates> vector_coordinates=std::nullopt;
};

struct BatchStoreRegisters {
    RegisterName descriptor, element_shift; // Four SGPRs and one SGPR.
};

struct BatchAddressRegisters {
    // Two SGPR pairs. The split pair is live at each TL-09 handoff, then
    // becomes scratch. Prepad uses its low half. Store descriptors may
    // reuse these read-phase registers after the read setup ends.
    Reg split_offset, tile_offset;
    Reg read_guard, vector_scratch;
    Reg store_scratch, store_coordinate, store_guard;
    std::array<BatchReadRegisters,2> reads;
    std::array<BatchStoreRegisters,2> stores;
    std::optional<Reg> vector_edge_scratch=std::nullopt;
};

struct BatchAddresses {
    // Compose these fragments at their separate points in the kernel.
    KernelAssembly prepad, a_tile, a_descriptor_b_tile, b_descriptor_offsets, cd;
    std::array<BatchReadRegisters,2> reads;
    std::array<BatchStoreRegisters,2> stores;
    Reg batch_index;
    std::array<Reg,4> argument_addresses; // Original pair assignments; prepad may update A/B in place.
};

namespace batch_detail {

struct StyledOperand {
    Operand value;
    ReferenceOperand format{};

    StyledOperand(Operand value,ReferenceOperand format={})
        : value(std::move(value)),format(std::move(format)) {}
};

inline StyledOperand operand(StyledOperand styled) { return styled; }
inline StyledOperand operand(Reg value) { return {value}; }
inline StyledOperand operand(std::int64_t value) { return {value}; }
inline StyledOperand operand(std::string_view value) { return {std::string(value)}; }
inline StyledOperand operand(SymbolicInteger value) { return {value.value,value}; }

inline StyledOperand named(RegisterName value,unsigned offset=0,unsigned width=1,
    bool explicit_zero=false,bool explicit_base_zero=false) {
    const auto base=value.range.part(offset);
    return {Reg{base.bank,base.first,width},SymbolicRegister{{value,offset},explicit_zero,explicit_base_zero}};
}

inline StyledOperand hex(std::int64_t value) { return {value,IntegerStyle::hexadecimal}; }
inline StyledOperand brackets(Reg value,bool explicit_zero=false) { return {value,BracketRegister{explicit_zero}}; }

struct Writer : entry_detail::Writer {
    template<class... Args> void op(std::string comment,std::string_view opcode,Args... args) {
        const std::array<StyledOperand,sizeof...(Args)> values{operand(args)...};
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            instruction(opcode,{values[I].value...},{values[I].format...},std::move(comment));
        }(std::index_sequence_for<Args...>{});
    }

    template<class L,class R> void product(std::string_view comment,Reg pair,L lhs,R rhs) {
        multiply_u64([&](std::string_view code,Reg dest,L left,R right) {
            op(std::string(comment),code,dest,left,right);
        },pair.part(0),pair.part(1),lhs,rhs,true);
    }

    template<class Dest>
    void deferred_offset(RegisterName base,Slot slot,Reg scratch,Dest d0,Dest d1,char tensor) {
        const auto comment=std::string("Load batchOffset")+tensor+" from kernel args";
        assembly.sections.emplace_back(ReferenceInstructions{
            load_argument(slot,scratch,base.range),
            {{{{},named(base,0,2).format,IntegerStyle::hexadecimal},comment}}});
        wait("Wait for Matrix Address and Batch Offset Loads");
        op(std::string("Add batch offset to ")+tensor+" address (low)","s_add_u32",d0,d0,scratch.part(0));
        op(std::string("Add batch offset to ")+tensor+" address (high)","s_addc_u32",d1,d1,scratch.part(1));
    }
};

struct Tensor {
    char letter;
    RegisterName address, leading_stride, batch_stride, extent;
    std::optional<Slot> pointer_offset;
};

inline void route_check(Writer& w,Reg scratch,const BatchAddressInputs& in) {
    w.op(std::string(argument_type_mask_comment(in.argument_type_bits)),"s_and_b32",scratch,named(in.arg_type),hex(0xff));
    w.op("ArgType == 3 for General Batched GEMM","s_cmp_eq_u32",scratch,3);
}

inline void prepad(Writer& w,RegisterName address,unsigned bytes) {
    w.op("pre-pad to make room for possible pointer shift","s_sub_u32",
        named(address,0,1,true),named(address,0,1,true),bytes);
    w.op("pre-pad to make room for possible pointer shift","s_subb_u32",named(address,1),named(address,1),0);
}

inline void tile_offset(Writer& w,Reg tile,RegisterName group,unsigned macro_tile,const Tensor* a) {
    w.product("WorkGroup[01] * MT",tile,named(group),macro_tile);
    if (a) w.product("tlu=0, scaled tile-offset by stride",tile,tile.part(0),named(a->leading_stride));
}

inline void offsets(Writer& w,Reg slot,RegisterName batch,bool read) {
    pointer_slot_index([&](std::string_view code,StyledOperand dest,auto lhs,auto rhs) {
        w.op(read ? "Compute Offset into Pointer Array" : "Compute stride in bytes into Pointer Array",
            code,dest,lhs,rhs);
    },operand(slot.part(0)),named(batch),true);
}

inline void array_slot_address(Writer& w,Reg slot,RegisterName array) {
    w.op("Offsetting to the location [Lower half of address]","s_add_u32",
        slot.part(0),slot.part(0),named(array,0,1,true));
    w.op("Offsetting to the location [Higher half of address]","s_addc_u32",
        slot.part(1),named(array,1),0);
}

inline unsigned read_prepad(const BatchAddressInputs& in,const Tensor& tensor) {
    return in.prepad_bytes.at(tensor.letter-'A');
}

inline bool pointer_route(const BatchAddressInputs& in,const std::optional<PointerArrayOffsets>& offsets) {
    return offsets.has_value() || in.pointer_array_without_offsets;
}

inline void read_limits(Writer& w,const BatchReadRegisters& r,const Tensor& tensor,
    RegisterName k,SymbolicInteger unit_stride,Reg tile,Reg tmp,const BatchAddressInputs& in) {
    const auto lo=tmp.part(0), hi=tmp.part(1);
    const auto shadow=r.shadow_limit;
    const auto shadow_lo=named(shadow,0,1,true), shadow_hi=named(shadow,1);
    const auto reduce_stride=tensor.letter=='A' ? operand(unit_stride) : named(tensor.leading_stride);
    const auto free_stride=tensor.letter=='A' ? named(tensor.leading_stride) : operand(unit_stride);
    w.op("Init tensor size","s_mov_b64",named(shadow,0,2,false,true),1);
    const auto term=[&](RegisterName extent,StyledOperand stride) {
        w.op("(size-1)","s_sub_u32",lo,named(extent),1);
        w.product("stride x (size-1)",tmp,stride,lo);
        w.op("sum tensor size","s_add_u32",shadow_lo,shadow_lo,lo);
        w.op("sum tensor size","s_addc_u32",shadow_hi,shadow_hi,hi);
    };
    if (tensor.letter=='A') {
        term(k,reduce_stride);
        term(tensor.extent,free_stride);
    } else {
        term(tensor.extent,free_stride);
        term(k,reduce_stride);
    }
    w.op("sub tileStart","s_sub_u32",shadow_lo,shadow_lo,tile.part(0));
    w.op("sub tileStart","s_subb_u32",shadow_hi,shadow_hi,tile.part(1));
    w.op("Set limit to use bytes (multiple bpe)","s_lshl_b64",
        named(shadow,0,2),named(shadow,0,2),in.input_element_shift);
    w.op("extend limit for pre-pad","s_add_u32",shadow_lo,shadow_lo,read_prepad(in,tensor));
    w.op("extend limit for pre-pad","s_addc_u32",shadow_hi,shadow_hi,0);
    w.op("are we within 2^32?","s_cmp_eq_u32",shadow_hi,0);
    w.op("Move shadow to real if we are within 2^32","s_cselect_b32",
        named(r.descriptor,2),shadow_lo,in.buffer_limit);
}

inline void read_descriptor(Writer& w,const Tensor& tensor,const BatchReadRegisters& r,
    const BatchReadLabels& labels,const BatchAddressInputs& in,const BatchAddressRegisters& regs,
    Reg k,SymbolicInteger unit_stride,const std::optional<PointerArrayOffsets>& deferred) {
    const auto tmp=regs.split_offset, tile=regs.tile_offset;
    const auto lo=tmp.part(0), hi=tmp.part(1);
    const auto base=r.descriptor;
    const auto d0=named(base,0,1,true), d1=named(base,1);
    if (tensor.letter=='B')
        w.product("tlu=1, scaled unroll-offset by stride",tmp,lo,named(tensor.leading_stride));
    w.op("accum GsuOffset term to tilestart","s_add_u32",tile.part(0),tile.part(0),lo);
    w.op("accum GsuOffset term to tilestart","s_addc_u32",tile.part(1),tile.part(1),hi);
    read_limits(w,r,tensor,{in.extent_aliases[2],k},unit_stride,tile,tmp,in);
    const auto scale_tile=[&] {
        w.op("tileStart (multiple bpe)","s_lshl_b64",tile,tile,in.input_element_shift);
    };
    if (pointer_route(in,deferred)) {
        route_check(w,regs.read_guard,in);
        w.branch("s_cbranch_scc0",labels.strided);
        offsets(w,tmp,in.batch_index,true);
        w.op("Don't dereference Pointer array if SizesSum == 0","s_cmp_eq_u32",
            named({in.reduction_guard_alias,k}),hex(0));
        w.branch("s_cbranch_scc1",labels.done);
        array_slot_address(w,tmp,tensor.address);
        w.op("Load the Matrix Address in the Pointer Array","s_load_dwordx2",named(base,0,2),tmp,0);
        if (deferred) {
            w.wait("Wait for pointer-array SRD load before reusing base SGPR");
            w.deferred_offset(deferred->argument_base,*tensor.pointer_offset,tmp,d0,d1,tensor.letter);
        } else w.wait("Wait for the Matrix Address Load from the Pointer Array");
        prepad(w,base,read_prepad(in,tensor));
        scale_tile();
        w.op("SRD base = Address+ tileStart0","s_add_u32",d0,tile.part(0),d0);
        w.op("SRD base = Address+ tileStart1","s_addc_u32",d1,tile.part(1),d1);
        w.branch("s_branch",labels.done);
        w.label(labels.strided,"Computing the Batch Matrix's base address for Strided Batched GEMM");
    }
    w.product("Stride*WG",tmp,named(tensor.batch_stride),named(in.batch_index));
    w.op("accum wg term to tilestart","s_add_u32",tile.part(0),tile.part(0),lo);
    w.op("accum wg term to tilestart","s_addc_u32",tile.part(1),tile.part(1),hi);
    scale_tile();
    w.op("SRD base = Address+ tileStart0","s_add_u32",d0,named(tensor.address,0,1,true),tile.part(0));
    w.op("SRD base = Address+ tileStart1","s_addc_u32",d1,named(tensor.address,1),tile.part(1));
    if (pointer_route(in,deferred)) w.label(labels.done,"End Computing the Batch Matrix's base address for Strided Batched");
    w.op("Set bits 127_96 in SRD","s_mov_b32",named(base,3),in.srd_control);
}

inline void final_read_offsets(Writer& w,const Tensor& tensor,const BatchReadRegisters& r,
    Reg tmp,const BatchAddressInputs& in) {
    const bool first=tensor.letter=='A';
    const auto& coordinates=r.vector_coordinates;
    const auto tile=coordinates ? coordinates->tile : r.lane_tile;
    const auto unroll=coordinates ? coordinates->unroll : r.lane_unroll;
    w.block(std::string("global read addresses: final offsets ")+char(tensor.letter-'A'+'a'));
    w.comment("=============================================================");
    for (unsigned i=0;i<r.lane_offset.range.width;++i) {
        auto lane=named(r.lane_offset,i,1,true);
        std::get<SymbolicRegister>(lane.format).extra_offset=0;
        const auto address=named(r.lane_offset,i,1,true);
        const auto other=first ? unroll : tile.part(i);
        const auto strided=first ? tile.part(i) : unroll;
        w.op("mul d1 lower","v_mul_lo_u32",tmp,named(tensor.leading_stride),brackets(strided));
        w.op("accumulate K lower","v_add_co_u32",lane,std::string_view("vcc"),brackets(other),brackets(tmp,true));
        w.op("add prepad for pointer shift","v_add_u32",lane,hex(read_prepad(in,tensor)>>in.input_element_shift),lane);
        w.op(" (multiple bpe)","v_lshlrev_b32",address,in.input_element_shift,address);
    }
    if (!coordinates) for (unsigned i=0;i<r.scalar_offsets.range.width;++i) {
        const auto dst=named(r.scalar_offsets,i,1,true);
        w.op(first ? "compute offset diff (scaled tileDim)" : "compute offset diff (scaled unrollDim)",
            "s_mul_i32",dst,named(tensor.leading_stride),in.scalar_offset_steps[first ? 0 : 1]*(i+1));
        w.op(" (multiple bpe)","s_lshl_b32",dst,dst,in.input_element_shift);
    }
    w.comment("=============================================================");
}

inline void vector_edge(Writer& w,const Tensor& tensor,const BatchReadRegisters& read,
    RegisterName group,unsigned tile,unsigned margin,Reg scalar,Reg edge) {
    const auto offset=read.vector_coordinates.value().tile;
    const auto reg_name=[](Reg value) { return "v"+std::to_string(value.first); };
    const bool first=tensor.letter=='A';
    const std::string extent=first ? "Size0I" : "Size1J";
    w.block(first ? "global read addresses: shift a" : "global read addresses: shift b");
    w.op("WorkGroup[01] * MT","s_mul_i32",scalar,named(group),tile);
    w.op("edge = "+extent+" - WG*MT","s_sub_u32",scalar,named(tensor.extent),scalar);
    w.op("edge -= margin("+std::to_string(margin)+")","s_sub_u32",scalar,scalar,margin);
    w.op("edge vgpr = "+extent+"- WG*MT - margin("+std::to_string(margin)+")","v_mov_b32",edge,scalar);
    for (unsigned i=0;i<offset.width;++i) {
        const auto lane=offset.part(i);
        w.op("offset = (offset < edge) ? offset("+reg_name(lane)+") : edge("+reg_name(edge)+")",
            "v_min_i32",lane,edge,lane);
    }
}

inline void store_init(Writer& w,const Tensor& tensor,const BatchStoreRegisters& r,
    const BatchStoreLabels& labels,const BatchAddressInputs& in,Reg scratch,bool pointer_route) {
    const auto srd=named(r.descriptor,0,2,false,true);
    const auto original=named(tensor.address,0,2,false,true);
    const auto set_original=[&] { w.op("init SRD base address","s_mov_b64",srd,original); };
    const auto suffix=[&](std::string_view prefix) { return std::string(prefix)+tensor.letter; };
    if (pointer_route) {
        w.op("Restore GSU","s_and_b32",scratch,named(in.gsu),hex(split_count_mask(in.store_init_split_encoding)));
        w.op("GSU == 1 ?","s_cmp_eq_u32",scratch,1);
        w.op("Handling General Batched GEMM SRD initialization","s_cbranch_scc1",labels.route_check);
        set_original();
        w.op("End of handling General Batched GEMM SRD initialization","s_branch",labels.init_done);
        w.label(labels.route_check,suffix("Check if ArgType is for General Batched GEMM for "));
        route_check(w,scratch,in);
        w.branch("s_cbranch_scc0",labels.regular_init);
        w.op("General Batched GEMM, Srd initialized to 0","s_branch",labels.pointer_init);
        w.label(labels.regular_init,suffix("Regular SRD initialization for non-General Batched GEMM for "));
        set_original();
        w.branch("s_branch",labels.init_done);
        w.label(labels.pointer_init,"Handling General Batched GEMM SRD initialization");
        w.op("init SRD to 0","s_mov_b64",srd,0);
        w.label(labels.init_done,"End of handling General Batched GEMM SRD initialization");
    } else {
        set_original();
    }
    w.op("","s_mov_b32",named(r.descriptor,2),in.buffer_oob);
    w.op("Set bits 127_96 in post-loop SRD","s_mov_b32",named(r.descriptor,3),in.srd_control);
    w.blank();
}

inline void store_stride(Writer& w,const Tensor& tensor,const BatchStoreRegisters& r,
    Reg scratch,StyledOperand coordinate,RegisterName stride,std::string coordinate_text) {
    w.product(std::string("Scale")+tensor.letter+' '+coordinate_text+" by Stride",scratch,coordinate,named(stride));
    w.op("scale by bpe","s_lshl_b64",scratch,scratch,named(r.element_shift));
    const auto d0=named(r.descriptor,0,1,true), d1=named(r.descriptor,1);
    w.op("add lo to SRD","s_add_u32",d0,d0,scratch.part(0));
    w.op("add hi to SRD","s_addc_u32",d1,d1,scratch.part(1));
}

inline void store_batch(Writer& w,const Tensor& tensor,const BatchStoreRegisters& r,
    const BatchStoreLabels& labels,const BatchAddressInputs& in,const BatchAddressRegisters& regs,
    const std::optional<PointerArrayOffsets>& deferred) {
    const auto scratch=regs.store_scratch;
    w.op("Restore GSU","s_and_b32",scratch.part(1),named(in.gsu),hex(0xfff));
    if (pointer_route(in,deferred)) {
        w.op("GSU == 1 ?","s_cmp_eq_u32",scratch.part(1),1);
        w.branch("s_cbranch_scc0",labels.strided);
        route_check(w,regs.store_guard,in);
        w.branch("s_cbranch_scc1",labels.pointer);
        w.label(labels.strided,"Computing the Batch Matrix's base address for Strided Batched GEMM");
    }
    store_stride(w,tensor,r,scratch,named(in.batch_index),tensor.batch_stride,
        "s["+std::string(in.batch_index.name)+"]");
    if (!pointer_route(in,deferred)) return;
    w.branch("s_branch",labels.done);
    w.label(labels.pointer,"Computing the Batch Matrix's base address for General Batched GEMM");
    offsets(w,scratch,in.batch_index,false);
    array_slot_address(w,scratch,tensor.address);
    // The K0 instruction aliases the destination and slot base. The wait
    // publishes the matrix pointer before the same pair is reused again.
    w.op("Load the Matrix Address in the Pointer Array","s_load_dwordx2",scratch,scratch,0);
    w.wait("Wait for the Matrix Address Load from the Pointer Array");
    const auto d0=named(r.descriptor,0,1,true), d1=named(r.descriptor,1);
    w.op("Offsetting within the Batch Matrix [Lower half of address]","s_add_u32",d0,d0,scratch.part(0));
    w.op("Offsetting within the Batch Matrix [Higher half of address]","s_addc_u32",d1,d1,scratch.part(1));
    if (deferred) {
        w.assembly.sections.emplace_back(ReferenceInstructions{
            load_argument(*tensor.pointer_offset,scratch,deferred->argument_base.range),
            {{{{},named(deferred->argument_base,0,2).format,IntegerStyle::hexadecimal},
                std::string("Load batchOffset")+tensor.letter+" from kernel args"}}});
        w.wait("Wait for Matrix Address and Batch Offset Loads");
        w.op("Add matrix address to SRD (low)","s_add_u32",d0,d0,scratch.part(0));
        w.op("Add matrix address to SRD (high)","s_addc_u32",d1,d1,scratch.part(1));
    }
    w.label(labels.done,std::string("End of label GeneralBatchedGemmLoad")+tensor.letter);
}

inline void shape(Reg reg,Bank bank,unsigned width,unsigned alignment=1) {
    reg.validate();
    if (reg.bank!=bank || reg.width!=width || reg.first%alignment)
        throw std::invalid_argument("batch transport register shape");
}

inline void no_overlap(const auto& writes,const auto& live) {
    for (std::size_t i=0;i<writes.size();++i) {
        grouped_detail::disjoint(writes[i],live);
        grouped_detail::disjoint(writes[i],std::span(writes).first(i));
    }
}

inline void validate(const RoutedArguments& arguments,const BatchAddressInputs& in,
    const BatchAddressRegisters& r) {
    const auto& f=arguments.fields;
    const auto scalar=[](Reg value,unsigned width=1,unsigned align=1) { shape(value,Bank::Scalar,width,align); };
    const auto vector=[](Reg value) { shape(value,Bank::Vector,1); };
    const std::array live{in.arg_type.range,in.gsu.range,in.mapped_x.range,in.mapped_y.range,in.batch_index.range,
        f.m,f.n,f.batch,f.k,f.alpha,f.beta};
    for (const auto value:live) scalar(value);
    no_overlap(live,std::array<Reg,0>{});
    const std::array matrices{f.a,f.b,f.c,f.d,f.stride_a,f.stride_b,f.stride_c,f.stride_d};
    for (std::size_t i=0;i<matrices.size();++i) scalar(matrices[i],2,i<4 ? 2 : 1);
    no_overlap(matrices,live);
    scalar(r.split_offset,2,2); scalar(r.tile_offset,2,2); scalar(r.read_guard);
    scalar(r.store_scratch,2,2); scalar(r.store_coordinate); scalar(r.store_guard);
    vector(r.vector_scratch);
    std::vector<Reg> read_writes{r.split_offset,r.tile_offset,r.read_guard,r.vector_scratch};
    std::vector<Reg> read_lanes;
    std::vector<Reg> descriptor_live;
    for (unsigned i=0;i<r.reads.size();++i) {
        const auto& value=r.reads[i];
        scalar(value.descriptor.range,4,4); scalar(value.shadow_limit.range,2,2);
        vector(value.lane_tile); vector(value.lane_unroll);
        read_lanes.insert(read_lanes.end(),{value.lane_tile,value.lane_unroll});
        descriptor_live.insert(descriptor_live.end(),{value.descriptor.range,value.shadow_limit.range,value.lane_offset.range});
        if (const auto& coordinates=value.vector_coordinates) {
            const auto width=coordinates->tile.width;
            if ((width!=1 && width!=2) || (width==2 && (!in.tile_step[i] || i==1)))
                throw std::invalid_argument("batch vector-read tile step");
            shape(coordinates->tile,Bank::Vector,width);
            shape(value.lane_offset.range,Bank::Vector,width);
            vector(coordinates->unroll);
            read_writes.insert(read_writes.end(),{coordinates->tile,coordinates->unroll});
        } else {
            vector(value.lane_offset.range);
            const auto slots=value.scalar_offsets.range.width;
            if (!scalar_read_offset_width(slots) || !in.scalar_offset_steps[i])
                throw std::invalid_argument("batch scalar read offsets");
            scalar(value.scalar_offsets.range,slots);
            descriptor_live.push_back(value.scalar_offsets.range);
            if (in.edge_margin[i]) throw std::invalid_argument("batch edge margin needs vector-read coordinates");
        }
    }
    for (const auto& value:r.stores) {
        scalar(value.descriptor.range,4,4); scalar(value.element_shift.range);
    }
    if (in.edge_margin[0] || in.edge_margin[1]) {
        if (!r.vector_edge_scratch) throw std::invalid_argument("batch read edge needs a scratch VGPR");
        vector(*r.vector_edge_scratch);
        read_writes.push_back(*r.vector_edge_scratch);
    }
    read_writes.insert(read_writes.end(),descriptor_live.begin(),descriptor_live.end());
    const std::array store_writes{r.store_scratch,r.store_coordinate,r.store_guard,
        r.stores[0].descriptor.range,r.stores[1].descriptor.range};
    const std::array element_shifts{r.stores[0].element_shift.range,r.stores[1].element_shift.range};
    no_overlap(read_writes,live);
    no_overlap(read_writes,matrices);
    no_overlap(read_writes,element_shifts);
    no_overlap(read_writes,read_lanes);
    no_overlap(store_writes,live);
    no_overlap(store_writes,matrices);
    no_overlap(store_writes,element_shifts);
    no_overlap(store_writes,descriptor_live);
    const auto& deferred=arguments.pointer_array_offsets;
    if (bool(deferred)!=(arguments.form==ArgumentForm::PointerArray) ||
        (deferred && in.pointer_array_without_offsets))
        throw std::invalid_argument("batch pointer-array offset ABI");
    if (deferred) {
        const auto base=deferred->argument_base.range;
        scalar(base,2,2);
        grouped_detail::disjoint(base,live);
        grouped_detail::disjoint(base,matrices);
        no_overlap(read_writes,std::array{base});
        no_overlap(store_writes,std::array{base});
        for (const auto slot:{deferred->a,deferred->b,deferred->c,deferred->d})
            if (slot.argument.type!=Value::U64 || slot.offset%4)
                throw std::invalid_argument("pointer-array byte offset slot");
    }
    if (!in.macro_tile_x || in.macro_tile_y.value<=0 || in.input_element_shift>3)
        throw std::invalid_argument("batch transport geometry");
    const auto element_bytes=1u<<in.input_element_shift;
    for (const auto bytes:in.prepad_bytes)
        if (!bytes || bytes%element_bytes) throw std::invalid_argument("batch pointer prepadding");
}

} // namespace batch_detail

inline BatchAddresses emit_batch_addresses(const RoutedArguments& arguments,
    const BatchAddressInputs& in,const BatchAddressRegisters& r) {
    using namespace batch_detail;
    validate(arguments,in,r);
    const auto& f=arguments.fields;
    const auto& deferred=arguments.pointer_array_offsets;
    const std::array addresses{f.a,f.b,f.c,f.d};
    const std::array strides{f.stride_a,f.stride_b,f.stride_c,f.stride_d};
    const std::array extents{f.m,f.n,f.n,f.n};
    const std::array slots=deferred ? std::array{deferred->a,deferred->b,deferred->c,deferred->d} : std::array<Slot,4>{};
    const auto tensor=[&](unsigned i) {
        const auto& names=in.tensors[i];
        return Tensor{char('A'+i),{names.address,addresses[i]},{names.leading_stride,strides[i].part(0)},
            {names.batch_stride,strides[i].part(1)},{in.extent_aliases[i ? 1 : 0],extents[i]},
            deferred ? std::optional(slots[i]) : std::nullopt};
    };
    const auto a=tensor(0), b=tensor(1), c=tensor(2), d=tensor(3);
    Writer padding, first, a_then_b, last, output;
    if (pointer_route(in,deferred)) {
        route_check(padding,r.split_offset.part(0),in);
        padding.branch("s_cbranch_scc1",in.skip_prepad);
    }
    prepad(padding,a.address,read_prepad(in,a));
    prepad(padding,b.address,read_prepad(in,b));
    if (pointer_route(in,deferred)) padding.label(in.skip_prepad,"Skip pre-padding of address for pointer array case");
    padding.blank();

    const auto lane_value=[](Reg lane) { return "v"+std::to_string(lane.first); };
    const auto read_start=[](Writer& w,char tc) {
        w.comment(std::string("global read addresses: addresses ")+tc);
        w.comment("max read offset = size[n] * stride[n-1]");
    };
    first.comment("global read addresses: tile offset assignment a");
    first.comment("graTileAssignmentA = "+lane_value(r.reads[0].lane_tile));
    first.block("global read addresses: tile offset assignment b");
    first.comment("graTileAssignmentB = "+lane_value(r.reads[1].lane_tile));
    first.block("global read addresses: unroll assignment a");
    first.comment(lane_value(r.reads[0].lane_unroll));
    first.block("global read addresses: unroll assignment b");
    first.comment(lane_value(r.reads[1].lane_unroll));
    first.block("global read addresses: other free assignments");
    first.comment("s["+std::string(in.batch_index.name)+"]");
    constexpr std::array tile_names{"groA0I_","groB1J_"},unroll_names{"groAL_0","groBL_0"};
    for (unsigned i=0;i<r.reads.size();++i) {
        first.block(std::string("global read addresses: tile offsets ")+char('a'+i));
        const auto& read=r.reads[i];
        if (const auto& coordinates=read.vector_coordinates) {
            first.op(std::string(tile_names[i])+"0","v_mov_b32",coordinates->tile.part(0),read.lane_tile);
            for (unsigned j=1;j<coordinates->tile.width;++j)
                first.op(std::string(tile_names[i])+std::to_string(j)+" += LSP"+char('A'+i),
                    "v_add_co_u32",coordinates->tile.part(j),std::string_view("vcc"),in.tile_step[i],coordinates->tile.part(j-1));
        }
    }
    for (unsigned i=0;i<r.reads.size();++i) {
        first.block(std::string("global read addresses: unroll offsets ")+char('a'+i));
        if (const auto& coordinates=r.reads[i].vector_coordinates)
            first.op(unroll_names[i],"v_mov_b32",coordinates->unroll,r.reads[i].lane_unroll);
    }
    if (in.edge_margin[0])
        vector_edge(first,a,r.reads[0],in.mapped_x,in.macro_tile_x,in.edge_margin[0],
            r.split_offset.part(0),r.vector_edge_scratch.value());
    if (in.edge_margin[1])
        vector_edge(first,b,r.reads[1],in.mapped_y,unsigned(in.macro_tile_y.value),in.edge_margin[1],
            r.split_offset.part(0),r.vector_edge_scratch.value());
    first.blank();
    read_start(first,'a');
    tile_offset(first,r.tile_offset,in.mapped_x,in.macro_tile_x,&a);

    read_descriptor(a_then_b,a,r.reads[0],in.read_labels[0],in,r,f.k,in.unit_strides[0],deferred);
    a_then_b.blank();
    read_start(a_then_b,'b');
    tile_offset(a_then_b,r.tile_offset,in.mapped_y,unsigned(in.macro_tile_y.value),nullptr);

    read_descriptor(last,b,r.reads[1],in.read_labels[1],in,r,f.k,in.unit_strides[1],deferred);
    final_read_offsets(last,a,r.reads[0],r.vector_scratch,in);
    final_read_offsets(last,b,r.reads[1],r.vector_scratch,in);
    last.blank();

    store_init(output,d,r.stores[1],in.store_labels[1],in,r.store_scratch.part(0),pointer_route(in,deferred));
    store_init(output,c,r.stores[0],in.store_labels[0],in,r.store_scratch.part(0),pointer_route(in,deferred));
    output.blank();
    output.op("<- wg1*MT1","s_mul_i32",r.store_coordinate,in.macro_tile_y,named(in.mapped_y));
    for (unsigned i=0;i<2;++i) {
        const auto& t=i ? d : c;
        output.op("Restore GSU","s_and_b32",r.store_scratch.part(1),named(in.gsu),hex(0xfff));
        store_stride(output,t,r.stores[i],r.store_scratch,operand(r.store_coordinate),t.leading_stride,
            "s"+std::to_string(r.store_coordinate.first));
    }
    output.blank();
    store_batch(output,c,r.stores[0],in.store_labels[0],in,r,deferred);
    store_batch(output,d,r.stores[1],in.store_labels[1],in,r,deferred);
    output.blank();

    return {std::move(padding.assembly),std::move(first.assembly),std::move(a_then_b.assembly),
        std::move(last.assembly),std::move(output.assembly),r.reads,r.stores,in.batch_index.range,addresses};
}

} // namespace tensilelite::codegen
