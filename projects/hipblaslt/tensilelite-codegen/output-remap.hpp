// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-setup.hpp"
#include "output-variant.hpp"

namespace tensilelite::codegen {

struct StoreRemapGeometry {
    unsigned tile, wavefront, mfma_vector_width, store_vector_width;

    constexpr void validate() const {
        if(tile != 16 || wavefront != 64 || mfma_vector_width != 4 || store_vector_width != 2)
            throw std::invalid_argument("single-wave FP32 output remap requires 16x16, wave64, and 4-to-2 vectors");
    }
    constexpr unsigned pitch() const { return tile + std::max(mfma_vector_width, store_vector_width); }
    constexpr unsigned threads_per_column() const { return tile / store_vector_width; }
    constexpr unsigned columns_per_load() const { return wavefront / threads_per_column(); }
    constexpr unsigned lds_read_step_bytes() const { return pitch() * columns_per_load() * sizeof(float); }
    constexpr unsigned lds_bias_base() const { return pitch() * tile * sizeof(float); }
    constexpr unsigned lds_scale_offset() const { return wavefront * sizeof(float); }
};

struct StoreRemapRegisters {
    Reg x, y, local_column, lds_write, lds_read;
    Reg column_offset, quotient, pitch, local_row, wave_column;
    Reg origin_m, origin_n;
};

inline StoreCoordinates emit_single_wave_store_coordinates(const StoreCoordinateInputs& in,
    const StoreCoordinateRegisters& r, StoreRemapGeometry g, std::string before) {
    g.validate();
    if(in.tile_size != std::array{g.tile,g.tile})
        throw std::invalid_argument("store coordinates and remap geometry use different tiles");
    using Op=BatchReadOperand;
    StoreCoordinates result{{},r.coordinates,r.row_offsets};
    auto& out=result.instructions;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> values,std::string note={},
                        std::string prefix={}) {
        emit_batch_read_instruction(out,op,values,std::move(note),std::move(prefix));
    };
    const auto x=r.coordinates[0],y=r.coordinates[1],t=r.lane_scratch,w=r.wave;
    const auto serial=in.serial.full();
    const auto wave_shift=std::countr_zero(g.wavefront),tile_shift=std::countr_zero(g.tile);
    const auto tn=std::to_string(t.first),wn=std::to_string(w.first),xn=std::to_string(x.first);
    emit("v_lshrrev_b32",{w,wave_shift,serial},"// "+wn+" = Serial / "+std::to_string(g.wavefront),
         std::move(before)+"/* computeStoreVgprs */\n");
    emit("v_lshrrev_b32",{t,0,w},"// "+tn+" = "+wn+" / 1");
    emit("v_lshlrev_b32",{y,tile_shift,t},"// wave coordination offset 1");
    emit("v_and_b32",{t,g.tile-1,serial},"// v"+tn+" = v["+std::string(in.serial.alias)+"] % "+std::to_string(g.tile));
    emit("v_add_lshl_u32",{y,t,y,0},"// coordination 1 = vwB *(wave_id1 + tid1)");
    emit("v_mul_lo_u32",{r.row_offsets[0],y,in.stride_c.full()},"//  offset 1");
    emit("v_mul_lo_u32",{r.row_offsets[1],y,in.stride_d.full()},"//  offset 1");
    emit("v_and_b32",{t,0,w},"// v"+tn+" = v"+wn+" % 1");
    emit("v_lshlrev_b32",{t,tile_shift,t},"// wave coordination offset 0");
    emit("v_and_b32",{x,g.wavefront-1,serial},"// v"+xn+" = v["+std::string(in.serial.alias)+"] % "+std::to_string(g.wavefront));
    emit("v_lshrrev_b32",{x,tile_shift,x},"// "+xn+" = "+xn+" / "+std::to_string(g.tile));
    emit("v_lshlrev_b32",{x,std::countr_zero(g.mfma_vector_width),x},"// thread0 * continuous_output");
    emit("v_add_lshl_u32",{x,t,x,0},"// coordination 0 = vwA *(wave_id0 + tid0)");
    emit_store_tile_origins(out,in,r);
    return result;
}

inline ReferenceProgram emit_single_wave_remap(const StoreCoordinateInputs& in, const StoreRemapRegisters& r,
    const BatchReadBinding& log2_bytes, StoreRemapGeometry g) {
    g.validate();
    if(in.tile_size != std::array{g.tile,g.tile})
        throw std::invalid_argument("store coordinates and remap geometry use different tiles");
    validate_guard_scalar(log2_bytes.reg);
    using Op=BatchReadOperand;
    const auto hex=[](unsigned x) { return Op{x,HexImmediate{}}; };
    const auto read_shift=std::countr_zero(g.threads_per_column());
    const auto vector_shift=std::countr_zero(g.store_vector_width);
    const auto wave_shift=std::countr_zero(g.wavefront);
    const auto wave=std::to_string(g.wavefront);
    const auto serial=in.serial.full(),bpe=log2_bytes.full();
    const auto x=r.x,y=r.y,c=r.local_column,q=r.quotient,l=r.local_row,
        w=r.wave_column,off=r.column_offset,p=r.pitch;
    ReferenceProgram out;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> values,std::string note,
                        std::string before={}) {
        emit_batch_read_instruction(out,op,values,std::move(note),std::move(before));
    };
    const auto divide_wave=[&](Reg quotient, const Op& source,std::string key,std::string before={}) {
        emit("v_lshrrev_b32",{quotient,wave_shift,source},"// "+std::to_string(quotient.first)+" = "+key+" / "+wave,
             std::move(before));
        emit("v_and_b32",{x,g.wavefront-1,source},"// "+std::to_string(x.first)+" = "+key+" % "+wave);
    };
    const auto relative_column=[&] {
        emit("v_lshrrev_b32",{q,hex(read_shift),x},"// tid / nThreadPerCol");
        emit("v_add_u32",{c,w,q},"// coord1 offset in MacroTile");
    };
    divide_wave(y,serial,"Serial","/* Store Remap Local Write address */\n");
    emit("v_mul_lo_u32",{w,hex(g.tile),y},"// coord1 offset of LDS for each Wave");
    emit("v_and_b32",{y,hex(g.tile-1),serial},"// coord1 offset of LDS for each thread");
    emit("v_add_u32",{y,w,y},"// coord1 offset in MacroTile");
    emit("v_mov_b32",{p,hex(g.pitch())},"// lds stride = MT0 + PAD");
    emit("v_mul_lo_u32",{off,y,p},"// lds coord1 offset = Col-id* lds stride");
    divide_wave(q,x,std::to_string(x.first));
    emit("v_lshrrev_b32",{l,hex(std::countr_zero(g.tile)),x},"// tid / matrixInstN");
    emit("v_lshlrev_b32",{l,hex(std::countr_zero(g.mfma_vector_width)),l},
         "// lds coord0 offset *= 4 (each thread hold 4 element)");
    emit("v_mad_u32_u24",{l,g.tile,q,l},"// coord0 += waveCoord0 * wave M shape(blockM*MiM)");
    emit("v_add_lshl_u32",{r.lds_write,off,l,bpe},"// local write C address");
    divide_wave(y,serial,"Serial","\n/* Store Remap Local Read address */\n");
    emit("v_mul_lo_u32",{w,hex(g.tile),y},"// coord1 offset of LDS for each Wave");
    relative_column();
    emit("v_mul_lo_u32",{off,c,p},"// lds coord1 offset = Col-id* lds stride");
    emit("v_and_b32",{l,hex(g.threads_per_column()-1),x},"// coord0 offset of LDS for each thread");
    emit("v_lshlrev_b32",{l,hex(vector_shift),l},"// lds coord0 offset *= gwvw (each thread hold gwvw element)");
    emit("v_add_lshl_u32",{r.lds_read,off,l,bpe},"// local read C address");
    divide_wave(y,serial,"Serial","\n/* Store Remap global write coord0 and coord1 */\n");
    emit("v_mul_lo_u32",{w,hex(g.tile),y},"// coord1 offset of global memory for each Wave");
    divide_wave(y,x,std::to_string(x.first));
    emit("v_mad_u32_u24",{w,g.tile,y,w},"// waveCoord1 += waveCoord0 * MiN / WaveGroupM");
    relative_column();
    emit("s_mul_i32",{r.origin_m,hex(g.tile),in.tile_x.full()},
         "// s"+std::to_string(r.origin_m.first)+" = wg0*MT0");
    emit("v_add_co_u32",{x,Op{"vcc"},r.origin_m,l},"// coord0 = coord0 + wg0 * MT0");
    emit("s_mul_i32",{r.origin_n,Op{g.tile,ReferenceConstant{"MT1"}},in.tile_y.full()},"// <- wg1*MT1");
    emit("v_add_co_u32",{y,Op{"vcc"},r.origin_n,c},"// coord1 = tid1*VW + wg1*MT1");
    out.trailer="\n// Skip barrier: NumThreads="+wave+"StoreRemap Start\n\n";
    return out;
}

struct RemappedOutputRegisters {
    Reg values,bias,scale,activation_temp,bias_address,shared_address,read_values,store_address;
};

inline void emit_output_remap_lds_write(ReferenceProgram& out,const StoreRemapRegisters& remap,
    Reg values,unsigned byte_offset) {
    out.emit("ds_write_b"+std::to_string(values.width*32),{remap.lds_write,values},
        {.comment="// storeRemap lw",.instruction_modifier="offset:"+std::to_string(byte_offset)});
}

inline void emit_output_remap_lds_reads(ReferenceProgram& out,const StoreRemapRegisters& remap,
    StoreRemapGeometry g,Reg reads) {
    if(reads.width!=g.mfma_vector_width)
        throw std::invalid_argument("remap LDS read must cover the full MFMA vector");
    const auto lds_read_bytes=std::to_string(g.store_vector_width*32);
    emit_batch_read_instruction(out,"s_waitcnt",{BatchReadOperand{"lgkmcnt(0)"}},"// wait for LDS write",
        "\n/* Handle local read and global write */\n");
    for(unsigned i=0;i<g.mfma_vector_width/g.store_vector_width;++i) {
        const Reg values{Bank::Vector,reads.first+i*g.store_vector_width,g.store_vector_width};
        out.emit("ds_read_b"+lds_read_bytes,{values,remap.lds_read},
            {.before=i==0?"\n":"",.comment="// storeRemap lr",
             .instruction_modifier="offset:"+std::to_string(i*g.lds_read_step_bytes())});
    }
}

inline void emit_output_remap_lds(ReferenceProgram& out,const StoreRemapRegisters& remap,
    StoreRemapGeometry g,std::span<const Reg> writes,Reg reads) {
    unsigned offset=0;
    for(const auto values:writes) {
        emit_output_remap_lds_write(out,remap,values,offset);
        offset+=values.width*sizeof(float);
    }
    if(offset!=g.mfma_vector_width*sizeof(float))
        throw std::invalid_argument("remap LDS write must cover the full MFMA vector");
    emit_output_remap_lds_reads(out,remap,g,reads);
}

inline void emit_output_remap_store_wait(ReferenceProgram& out) {
    emit_batch_read_instruction(out,"s_nop",{0},
        "// 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst","\n");
}

inline void emit_unmasked_remapped_store(ReferenceProgram& out, const OutputVariantInputs& in,
    const StoreRemapRegisters& remap,const RemappedOutputRegisters& r,StoreRemapGeometry g) {
    using Op=BatchReadOperand;
    const auto stores=g.mfma_vector_width/g.store_vector_width;
    emit_output_remap_lds(out,remap,g,std::span(&r.values,1),r.read_values);
    const auto descriptor=in.descriptor_d.full();
    const auto d=r.store_address;
    for(unsigned i=0;i<stores;++i) {
        if(i==0) emit_batch_read_instruction(out,"v_mov_b32",{d,remap.local_column},"// coord1","\n");
        else emit_batch_read_instruction(out,"v_add_u32",{d,remap.local_column,i*g.columns_per_load()},
            "// coord1 += nColPerLoad");
        emit_batch_read_instruction(out,"v_mul_lo_u32",{d,d,in.stride_d.full()},
            "// coord1 offset =  coord1 * StrideD");
        emit_batch_read_instruction(out,"v_add_lshl_u32",{d,d,remap.x,Op{2,HexImmediate{}}},
            "// global write D address");
        emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt("+std::to_string(stores-i-1)+")"}},
            "// wait for LDS read");
        const Reg values{Bank::Vector,r.read_values.first+i*g.store_vector_width,g.store_vector_width};
        out.emit("buffer_store_dwordx"+std::to_string(g.store_vector_width),
            {values,d,descriptor.value,std::int64_t{0}},{.comment="// store D StoreRemapVectorWidth",
             .operands={{},{},descriptor.display},.instruction_modifier="offen offset:0"});
    }
    emit_output_remap_store_wait(out);
}

struct MaskedRemappedStore {
    std::array<BatchReadBinding,2> extents;
    std::array<Reg,2> position,masks;
    Reg address,read_values;
};

inline void emit_masked_remapped_buffer_stores(ReferenceProgram& out,const OutputVariantInputs& in,
    const StoreRemapRegisters& remap,const MaskedRemappedStore& r,StoreRemapGeometry g) {
    using Op=BatchReadOperand;
    const auto stores=g.mfma_vector_width/g.store_vector_width;
    const auto descriptor=in.descriptor_d.full();
    const auto [x,y]=r.position;
    const auto d=r.address;
    for(unsigned row=0;row<stores;++row) {
        emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt("+std::to_string(stores-row-1)+")"}},
            "// wait for LDS read",row==0?"\n":"");
        const auto delta=row*g.columns_per_load();
        for(unsigned col=0;col<g.store_vector_width;++col) {
            emit_batch_read_instruction(out,"v_add_u32",{y,remap.y,delta},"// coord1 += nColPerLoad");
            emit_batch_read_instruction(out,"v_add_u32",{x,remap.x,col},"// coord0 += element index of load vector");
            emit_batch_read_instruction(out,"v_add_u32",{d,remap.local_column,delta},"// offset coord1 += nColPerLoad");
            emit_output_bounds_mask(out,r.position,r.extents,r.masks);
            emit_batch_read_instruction(out,"v_mul_lo_u32",{d,d,in.stride_d.full()},"// coord1 element offset =  coord1 * StrideD");
            emit_batch_read_instruction(out,"v_add_lshl_u32",{d,d,x,Op{2,HexImmediate{}}},"// scale to BPE");
            emit_batch_read_instruction(out,"v_cndmask_b32",{d,-1,d,r.masks[1]},"// clip if OOB. offset");
            out.emit("buffer_store_dword",{r.read_values.part(row*g.store_vector_width+col),d,descriptor.value,std::int64_t{0}},
                {.comment="// store D StoreRemapVectorWidth",.operands={{},{},descriptor.display},
                 .instruction_modifier="offen offset:0"});
        }
    }
    emit_output_remap_store_wait(out);
}

inline void emit_masked_remapped_store(ReferenceProgram& out,const OutputVariantInputs& in,
    const StoreRemapRegisters& remap,const MaskedRemappedStore& r,StoreRemapGeometry g,
    std::span<const Reg> writes) {
    emit_output_remap_lds(out,remap,g,writes,r.read_values);
    emit_masked_remapped_buffer_stores(out,in,remap,r,g);
}

struct RemappedOutputBeta {
    BatchReadBinding beta,descriptor_c;
    Reg values,address;
};

struct OrdinaryRemappedOutputLabels {
    std::string_view full_tile,activation_suffix,output_end,full_tile_end;
};

inline BatchReadOperand remapped_output_value(const BatchReadBinding& value_alias,Reg value) {
    return {value,ReferenceRegister{std::string(value_alias.alias),value.first-value_alias.reg.first,false,{},value.width==2}};
}

inline Reg remapped_output_pair(Reg value,unsigned offset) {
    return {Bank::Vector,value.first+offset,2};
}

inline void emit_remapped_vector_epilogue(ReferenceProgram& out,const OutputVariantInputs& in,
    Reg values,Reg scale,Reg bias,Reg activation_temp,Activation activation,const OutputBetaValue* beta) {
    for(unsigned i=0;i<values.width;i+=2) {
        const auto value=remapped_output_value(in.value_alias,remapped_output_pair(values,i));
        emit_batch_read_instruction(out,"v_pk_mul_f32",{value,remapped_output_pair(scale,i),value},
            "// *= ScaleAlphaVecVMulPK("+std::to_string(scale.first)+")("+std::to_string(i)+")");
    }
    if(beta)
        for(unsigned i=0;i<values.width;++i)
            emit_output_beta_fma(out,remapped_output_value(in.value_alias,values.part(i)),{beta->old_c.part(i),beta->beta});
    for(unsigned i=0;i<values.width;i+=2) {
        const auto value=remapped_output_value(in.value_alias,remapped_output_pair(values,i));
        emit_batch_read_instruction(out,"v_pk_add_f32",{value,remapped_output_pair(bias,i),value},"// C += bias");
    }
    for(unsigned i=0;i<values.width;++i)
        emit_output_activation(out,activation,remapped_output_value(in.value_alias,values.part(i)),activation_temp,in.activation);
}

inline std::string remapped_alpha_note(unsigned groups) {
    std::string note="\n/* rC *= alpha batchElements=[";
    for(unsigned i=0;i<groups;++i) {
        if(i) note+=", ";
        note+="(0, 0, 0, "+std::to_string(i)+")";
    }
    return note+"] */\n";
}

inline void emit_full_tile_remapped_variants(ReferenceProgram& out,const OutputVariantInputs& in,
    AccumulatorRange accumulators,
    const StoreCoordinates& coordinates,const StoreRemapRegisters& remap,const RemappedOutputRegisters& r,
    StoreRemapGeometry g,std::string_view activation_suffix,std::string_view output_end,
    const std::optional<BatchReadBinding>& alpha={},const std::optional<RemappedOutputBeta>& beta={}) {
    g.validate();
    if(in.tile_m!=g.tile || accumulators.width!=g.mfma_vector_width || r.values.width!=accumulators.width ||
       r.bias.width!=r.values.width || r.scale.width!=r.values.width || r.read_values.width!=r.values.width)
        throw std::invalid_argument("remap bindings do not cover the configured output vector");
    if(alpha && (alpha->reg.bank!=Bank::Scalar || alpha->reg.width!=2))
        throw std::invalid_argument("remapped output alpha must be a scalar pair");
    if(beta && (!alpha || beta->beta.reg.bank!=Bank::Scalar || beta->beta.reg.width!=1 ||
       beta->descriptor_c.reg.bank!=Bank::Scalar || beta->descriptor_c.reg.width!=4 ||
       beta->values.bank!=Bank::Vector || beta->values.width!=r.values.width ||
       beta->address.bank!=Bank::Vector || beta->address.width!=1))
        throw std::invalid_argument("remapped output beta must bind C and its complete load vector");
    using Op=BatchReadOperand;
    emit_output_activation_dispatch(out,in.activation.type,activation_suffix,
        "\n/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=1 */\n");
    const auto activation_end=output_activation_label("End",activation_suffix);
    for(const auto& [activation,name]:output_activation_cases) {
        out.label(output_activation_label(name,activation_suffix));
        const auto x=coordinates.coordinates[0],d_offset=coordinates.row_offsets[1];
        auto before=workspace_store_batch_preamble(0,false,false,beta.has_value(),g.mfma_vector_width)+
            "/* (d1,vc1,d0,vc0)=(0,0,0,0) */\n";
        if(beta) {
            emit_output_shared_address(out,beta->address,coordinates.row_offsets[0],x,std::move(before));
            emit_output_c_load(out,beta->descriptor_c,beta->values,beta->address);
            before.clear();
        }
        emit_output_bias_address(out,r.bias_address,x,remap.origin_m,g.tile,in.workgroup_m,
            std::move(before));
        emit_batch_read_instruction(out,"v_add_u32",{r.bias_address,g.lds_bias_base(),r.bias_address},"// add lds offset");
        emit_output_bias_scale_lds_reads(out,in,r.bias_address,r.bias,r.scale,true);
        emit_output_shared_address(out,r.shared_address,d_offset,x);
        for(unsigned i=0;i<accumulators.width;++i)
            emit_workspace_store_value(out,in.value_alias,r.values.part(i),accumulators,i);
        if(alpha) {
            for(unsigned i=0;i<accumulators.width;i+=2)
                emit_output_alpha_pair(out,in.value_alias,remapped_output_pair(r.values,i),*alpha,
                    i==0 ? remapped_alpha_note(1) : "");
        }
        if(beta) {
            emit_batch_read_instruction(out,"s_waitcnt",{0},
                "// vlcnt(0) = 1 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)",
                "\n/* apply mask, calc new C and issue writes */\n\n");
        } else {
            emit_interior_output_wait(out,false,0);
        }
        const auto beta_values=beta ? std::optional{OutputBetaValue{beta->values,beta->beta}} : std::nullopt;
        emit_remapped_vector_epilogue(out,in,r.values,r.scale,r.bias,r.activation_temp,activation,
            beta_values ? &*beta_values : nullptr);
        emit_unmasked_remapped_store(out,in,remap,r,g);
        if(activation!=output_activation_cases.back().kind) out.emit("s_branch",{activation_end});
    }
    out.label(activation_end);
    emit_batch_read_instruction(out,"s_branch",{Op{output_end}},"// jump to end");
}

inline ReferenceProgram emit_optimized_remapped_output(const OutputVariantInputs& in,AccumulatorRange accumulators,
    const StoreCoordinates& coordinates,const StoreRemapRegisters& remap,const RemappedOutputRegisters& r,
    const OptimizedOutputLabels& labels,StoreRemapGeometry g) {
    ReferenceProgram out;
    std::string release;
    for(const auto alias:labels.released_aliases) release+=".set "+std::string(alias)+", UNDEF\n";
    out.label(std::string(labels.partial_output),{.before=std::move(release)});
    out.label(std::string(labels.factor_output));
    out.label(std::string(labels.interior));
    emit_full_tile_remapped_variants(out,in,accumulators,coordinates,remap,r,g,{},labels.output_end);
    out.label(std::string(labels.output_end));
    out.emit("s_endpgm",{},{.before="\n",.comment="// Kernel End"});
    return out;
}

inline ReferenceProgram emit_ordinary_full_remapped_output(const OutputVariantInputs& in,
    AccumulatorRange accumulators,const StoreCoordinates& coordinates,const StoreRemapRegisters& remap,
    const RemappedOutputRegisters& r,const OrdinaryRemappedOutputLabels& labels,StoreRemapGeometry g,
    const BatchReadBinding& alpha,const std::optional<RemappedOutputBeta>& beta={}) {
    ReferenceProgram out;
    out.label(std::string(labels.full_tile));
    emit_full_tile_remapped_variants(out,in,accumulators,coordinates,remap,r,g,
        labels.activation_suffix,labels.output_end,alpha,beta);
    out.label(std::string(labels.full_tile_end));
    return out;
}

inline std::string remapped_edge_allocation_note(unsigned elements) {
    return "\n/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch="+
        std::to_string(elements)+" */\n";
}

inline std::string remapped_edge_batch_note(unsigned vector_width,unsigned elements,bool beta) {
    std::string coordinates;
    for(unsigned i=0;i<elements;++i) {
        if(i) coordinates+="; ";
        coordinates+="(0,0,0,"+std::to_string(i)+":vw"+std::to_string(vector_width)+")";
    }
    const auto padding=coordinates.size()<35 ? 35-coordinates.size() : 0;
    std::string note="/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=1 factorDim=0 */\n\n";
    note+=reference_separator;
    note+="/* Global Write ";
    if(beta) note+="Beta ";
    note+="Edge Batch #0 (d1,d0,vc1,vc0) = */\n/*    "+coordinates+std::string(padding,' ')+" */\n";
    note+=reference_separator;
    note+="\n/* calc coords, apply mask, and issue loads (if necessary) */\n";
    return note;
}

inline std::string remapped_workspace_note(bool edge,unsigned vector_width,unsigned elements) {
    if(edge) return remapped_edge_allocation_note(elements)+remapped_edge_batch_note(vector_width,elements,false);
    return "\n/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=1 */\n"+
        workspace_store_batch_preamble(0,false,false,false,vector_width);
}

inline void emit_edge_remap_element_x(ReferenceProgram& out,Reg x,Reg base_x,unsigned i,std::string before) {
    emit_batch_read_instruction(out,"v_add_co_u32",{x,BatchReadOperand{"vcc"},base_x,i},
        "// coord0.1: coord0 += d0*sg0*VW + vc0",std::move(before));
}

inline void emit_edge_remap_d_offset(ReferenceProgram& out,Reg address,Reg stride,Reg x,std::string before={}) {
    emit_batch_read_instruction(out,"v_add_lshl_u32",{address,stride,x,2},
        "// scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)",std::move(before));
}

inline void emit_remapped_workspace_batch(ReferenceProgram& out,const OutputVariantInputs& in,
    const StoreCoordinates& coordinates,const StoreRemapRegisters& remap,const RemappedOutputRegisters& store,
    const MaskedRemappedStore* masked,AccumulatorRange accumulators,StoreRemapGeometry g,Reg oob,
    std::span<const Reg> values,Reg address_range) {
    const auto x=coordinates.coordinates[0],stride=coordinates.row_offsets[1];
    auto before=remapped_workspace_note(masked!=nullptr,values.front().width,values.size());
    if(masked) {
        using Op=BatchReadOperand;
        emit_batch_read_instruction(out,"v_mov_b32",{oob,Op{0xfffff000,ReferenceConstant{"BufferOOB"}}},{},std::move(before));
        before.clear();
        for(unsigned i=0;i<values.size();++i) {
            const auto local_x=i?masked->position[0]:x;
            auto element_note="/* (d1,vc1,d0,vc0)=(0,0,0,"+std::to_string(i)+") */\n";
            if(i) {
                emit_edge_remap_element_x(out,local_x,x,i,std::move(element_note));
                element_note.clear();
            }
            emit_edge_remap_d_offset(out,address_range.part(i),stride,local_x,std::move(element_note));
        }
    } else {
        emit_output_shared_address(out,store.shared_address,stride,x,
            std::move(before)+"/* (d1,vc1,d0,vc0)=(0,0,0,0) */\n");
    }
    unsigned element=0;
    for(const auto value:values)
        for(unsigned word=0;word<value.width;++word)
            emit_workspace_store_value(out,in.value_alias,value.part(word),accumulators,element++);
    const auto first_write=out.formats.size();
    if(masked) emit_masked_remapped_store(out,in,remap,*masked,g,values);
    else emit_unmasked_remapped_store(out,in,remap,store,g);
    out.formats[first_write].before=remapped_alpha_note(values.size())+"\n/* apply mask, calc new C and issue writes */\n";
}

struct RemappedEdgeElement {
    Reg values,bias,scale,address,bias_address,c_values;
};

struct RemappedEdgeOutput {
    std::span<const RemappedEdgeElement> elements;
    MaskedRemappedStore stores;
    std::array<Reg,2> c_load_masks;
    Reg oob,activation_temp;
};

struct RemappedEdgeLabels {
    std::span<const std::string_view> entries;
    std::string_view activation_suffix,output_end;
};

inline void emit_remapped_edge_inputs(ReferenceProgram& out,const OutputVariantInputs& in,
    const StoreCoordinates& coordinates,const RemappedEdgeOutput& edge,StoreRemapGeometry g,
    const OutputBetaBindings* beta) {
    using Op=BatchReadOperand;
    emit_batch_read_instruction(out,"v_mov_b32",{edge.oob,Op{0xfffff000,ReferenceConstant{"BufferOOB"}}},{},
        remapped_edge_batch_note(edge.elements.front().values.width,edge.elements.size(),beta!=nullptr));
    for(unsigned i=0;i<edge.elements.size();++i) {
        const auto& element=edge.elements[i];
        const auto x=i?edge.stores.position[0]:coordinates.coordinates[0];
        auto before="/* (d1,vc1,d0,vc0)=(0,0,0,"+std::to_string(i)+") */\n";
        if(i) {
            emit_edge_remap_element_x(out,x,coordinates.coordinates[0],i,std::move(before));
            before.clear();
        }
        const auto read_x=edge.c_load_masks[0];
        const auto read_y=edge.c_load_masks[1];
        if(beta) {
            emit_output_bounds_mask(out,{x,coordinates.coordinates[1]},edge.stores.extents,edge.c_load_masks,
                std::move(before));
            before.clear();
            emit_output_masked_offset(out,element.address,coordinates.row_offsets[0],x,read_y,edge.oob,2,"C");
            emit_output_c_load(out,beta->descriptor_c,element.c_values,element.address);
        }
        emit_output_bias_address(out,element.bias_address,x,read_x.part(0),g.tile,in.workgroup_m,std::move(before));
        emit_batch_read_instruction(out,"v_add_u32",{element.bias_address,g.lds_bias_base(),element.bias_address},
            "// add lds offset");
        emit_output_bias_scale_lds_reads(out,in,element.bias_address,element.bias,element.scale,i==0);
        if(beta) emit_output_masked_offset(out,element.address,coordinates.row_offsets[1],x,read_y,edge.oob,2);
        else emit_edge_remap_d_offset(out,element.address,coordinates.row_offsets[1],x);
    }
}

inline void emit_remapped_edge_alpha(ReferenceProgram& out,const OutputVariantInputs& in,
    AccumulatorRange accumulators,const RemappedEdgeOutput& edge,const BatchReadBinding& alpha) {
    const BatchReadBinding scalar_alpha{alpha.reg.part(0),alpha.alias};
    std::array<Reg,4> values{};
    unsigned words=0;
    for(const auto& element:edge.elements) {
        for(unsigned i=0;i<element.values.width;++i) {
            const auto reg=element.values.part(i);
            emit_workspace_store_value(out,in.value_alias,reg,accumulators,words);
            values[words++]=reg;
        }
    }
    auto before=remapped_alpha_note(edge.elements.size());
    for(unsigned i=0;i<words;) {
        const auto reg=values[i];
        if(i+1<words && reg.first%2==0 && reg.first+1==values[i+1].first) {
            emit_output_alpha_pair(out,in.value_alias,remapped_output_pair(reg,0),alpha,std::move(before));
            i+=2;
        } else {
            const auto value=remapped_output_value(in.value_alias,reg);
            emit_batch_read_instruction(out,"v_mul_f32",{value,scalar_alpha.full(),value},"// *= alpha",std::move(before));
            ++i;
        }
        before.clear();
    }
}

inline void emit_remapped_edge_epilogue(ReferenceProgram& out,const OutputVariantInputs& in,
    const StoreRemapRegisters& remap,const RemappedEdgeOutput& edge,StoreRemapGeometry g,
    Activation activation,const OutputBetaBindings* beta) {
    using Op=BatchReadOperand;
    if(beta) emit_batch_read_instruction(out,"s_waitcnt",{0},"// wait for Beta, Bias LDS, ScaleAlphaVec");
    else emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt(0)"}},"// wait for Bias LDS, ScaleAlphaVec");
    const auto epilogue_start=out.formats.size();
    unsigned byte_offset=0;
    for(const auto& element:edge.elements) {
        const auto old_c=beta ? std::optional{OutputBetaValue{element.c_values,beta->beta}} : std::nullopt;
        if(element.values.width==1) {
            const auto value=remapped_output_value(in.value_alias,element.values);
            emit_output_scale_and_bias(out,value,element.scale,element.bias,old_c);
            emit_output_activation(out,activation,value,edge.activation_temp,in.activation);
        } else {
            emit_remapped_vector_epilogue(out,in,element.values,element.scale,element.bias,edge.activation_temp,
                activation,old_c ? &*old_c : nullptr);
        }
        emit_output_remap_lds_write(out,remap,element.values,byte_offset);
        byte_offset+=element.values.width*sizeof(float);
    }
    out.formats[epilogue_start].before="\n/* apply mask, calc new C and issue writes */\n";
    emit_output_remap_lds_reads(out,remap,g,edge.stores.read_values);
    emit_masked_remapped_buffer_stores(out,in,remap,edge.stores,g);
}

inline ReferenceProgram emit_remapped_edge_output(const OutputVariantInputs& in,AccumulatorRange accumulators,
    const StoreCoordinates& coordinates,const StoreRemapRegisters& remap,const RemappedEdgeOutput& edge,
    StoreRemapGeometry g,const RemappedEdgeLabels& labels,const BatchReadBinding& alpha,
    const OutputBetaBindings* beta=nullptr) {
    g.validate();
    if(edge.elements.empty() || accumulators.width!=g.mfma_vector_width ||
        alpha.reg.bank!=Bank::Scalar || alpha.reg.width!=2)
        throw std::invalid_argument("edge remap requires the complete accumulator vector and a scalar alpha pair");
    const auto width=edge.elements.front().values.width;
    if((width!=1 && width!=g.mfma_vector_width) || width*edge.elements.size()!=accumulators.width)
        throw std::invalid_argument("edge remap register groups do not cover the output vector");
    for(const auto& element:edge.elements)
        if(element.values.width!=width || element.scale.width!=width || element.bias.width!=width ||
            (beta && element.c_values.width!=width))
            throw std::invalid_argument("edge remap vector widths disagree");
    ReferenceProgram out;
    for(const auto label:labels.entries) out.label(std::string(label));
    emit_output_activation_dispatch(out,in.activation.type,labels.activation_suffix,
        remapped_edge_allocation_note(edge.elements.size()));
    const auto activation_end=output_activation_label("End",labels.activation_suffix);
    for(const auto& [activation,name]:output_activation_cases) {
        out.label(output_activation_label(name,labels.activation_suffix));
        emit_remapped_edge_inputs(out,in,coordinates,edge,g,beta);
        emit_remapped_edge_alpha(out,in,accumulators,edge,alpha);
        emit_remapped_edge_epilogue(out,in,remap,edge,g,activation,beta);
        if(activation!=output_activation_cases.back().kind) out.emit("s_branch",{activation_end});
    }
    out.label(activation_end);
    emit_batch_read_instruction(out,"s_branch",{labels.output_end},"// jump to end");
    return out;
}

}
