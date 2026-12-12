// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "grouped-arguments.hpp"

#include <utility>

namespace tensilelite::codegen {

struct OutputBatchPointerOffsets {
    Reg advanced_kernarg;
    Slot c,d;
};

struct OutputBatchInputs {
    Reg argument_type,split_config,workgroup_j,batch_index;
    unsigned tile_width;
    std::uint32_t buffer_oob,srd_flags;
    std::optional<OutputBatchPointerOffsets> pointer_offsets{};
    bool pointer_array_bases=false;

    constexpr bool has_pointer_arrays() const {
        return pointer_array_bases || pointer_offsets.has_value();
    }
};

struct OutputBatchRegisters {
    Reg srd_c,srd_d,scratch,tile_index,route_scratch,log2_bytes_c,log2_bytes_d;
};

struct OutputBatchTensorNames {
    std::string_view base,srd,tile_stride,batch_stride,log2_bytes;
};

struct OutputBatchNames {
    OutputBatchTensorNames c,d;
    std::string_view argument_type,split_config,workgroup_j,batch_index,kernarg;
    std::string_view tile_width,buffer_oob,srd_flags;
    std::string_view label_prefix="label_";
};

struct OutputBatchAddresses {
    ReferenceProgram instructions;
    Reg c,d;
};

inline ReferenceOperand output_reference_register(std::string_view name,unsigned offset=0,
                                                   bool range_from_base=false) {
    if(name.empty()) return {};
    return ReferenceRegister{std::string(name),offset,range_from_base,{},range_from_base};
}

inline ReferenceOperand output_reference_constant(std::string_view name) {
    if(name.empty()) return {};
    return ReferenceConstant{std::string(name)};
}

inline void validate_output_batch(const RoutedArguments& arguments,const OutputBatchInputs& in,
                                  const OutputBatchRegisters& regs) {
    const auto& f=arguments.fields;
    const auto live=std::array{f.c,f.d,f.stride_c0,f.stride_c1,f.stride_d0,f.stride_d1,
        in.argument_type,in.split_config,in.workgroup_j,in.batch_index,
        regs.log2_bytes_c,regs.log2_bytes_d,regs.srd_c,regs.srd_d,regs.scratch,regs.tile_index,regs.route_scratch};
    constexpr std::array widths{2u,2u,1u,1u,1u,1u,1u,1u,1u,1u,1u,1u,4u,4u,2u,1u,1u};
    constexpr std::size_t input_registers=12;
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=widths[i] || reg.first%reg.width)
            throw std::invalid_argument("output batch register shape");
        for(std::size_t j=0;i>=input_registers && j<i;++j)
            if(reg.first<live[j].first+live[j].width && live[j].first<reg.first+reg.width)
                throw std::invalid_argument("overlapping output batch live registers");
    }
    if(!in.tile_width)
        throw std::invalid_argument("output batch tile width");
    if(in.pointer_offsets) {
        if(arguments.route!=ArgumentRoute::Ordinary)
            throw std::invalid_argument("grouped output batch has no ordinary pointer offsets");
        const auto base=in.pointer_offsets->advanced_kernarg;
        for(const auto reg:std::span(live).subspan(input_registers))
            if(base.first<reg.first+reg.width && reg.first<base.first+base.width)
                throw std::invalid_argument("kernarg pointer overlaps output batch register");
        for(const auto slot:{in.pointer_offsets->c,in.pointer_offsets->d}) {
            if(slot.argument.type!=Value::U64 || slot.offset%4)
                throw std::invalid_argument("pointer-array byte offset field");
            validate_argument_load(slot,regs.scratch,base);
        }
    }
}

struct OutputTensorBatchAddress {
    char tensor;
    Reg base,tile_stride,batch_stride,srd,log2_bytes;
    OutputBatchTensorNames names;
};

inline void output_batch_split(ReferenceProgram& p,const OutputBatchInputs& in,
                               const OutputBatchNames& names,Reg scratch,std::int64_t mask,
                               std::string before={}) {
    p.emit("s_and_b32",{scratch,in.split_config,mask},
           {.before=std::move(before),.comment="// Restore GSU",
            .operands={{},output_reference_register(names.split_config),HexImmediate{}}});
}

inline void output_batch_type(ReferenceProgram& p,const OutputBatchInputs& in,
                              const OutputBatchNames& names,Reg scratch) {
    p.emit("s_and_b32",{scratch,in.argument_type,std::int64_t(0xff)},
           {.comment="// mask ArgType domain (bits 8+ = TDM wave id)",
            .operands={{},output_reference_register(names.argument_type),HexImmediate{}}});
    p.emit("s_cmp_eq_u32",{scratch,std::int64_t(3)},
           {.comment="// ArgType == 3 for General Batched GEMM"});
}

inline void output_batch_label(ReferenceProgram& p,const std::string& label,const std::string& comment) {
    p.label(label,{.comment=comment,.comment_column=label.size()+3});
}

inline void emit_output_batch_srd(ReferenceProgram& p,const OutputBatchInputs& in,
                                  const OutputBatchNames& names,const OutputTensorBatchAddress& tensor,
                                  Reg scratch,std::string before={}) {
    const auto suffix=std::string(1,tensor.tensor);
    const auto srd=Reg{Bank::Scalar,tensor.srd.first,2};
    const auto srd_pair=output_reference_register(tensor.names.srd,0,true);
    const auto base_pair=output_reference_register(tensor.names.base,0,true);
    const std::string handling="Handling General Batched GEMM SRD initialization";
    const std::string check=std::string(names.label_prefix)+"ArgTypeCheck"+suffix;
    const std::string regular=std::string(names.label_prefix)+"RegularSrdInitialization"+suffix;
    const std::string general=std::string(names.label_prefix)+"GeneralBatchedGemmSrdInitiation"+suffix;
    const std::string end=general+"_End";

    if(in.has_pointer_arrays()) {
        output_batch_split(p,in,names,scratch,0x3fff,std::exchange(before,{}));
        p.emit("s_cmp_eq_u32",{scratch,std::int64_t(1)},{.comment="// GSU == 1 ?"});
        p.emit("s_cbranch_scc1",{check},{.comment="// "+handling});
        p.emit("s_mov_b64",{srd,tensor.base},{.comment="// init SRD base address",
                                             .operands={srd_pair,base_pair}});
        p.emit("s_branch",{end},{.comment="// End of handling General Batched GEMM SRD initialization",
                                 .comment_column=52});
        output_batch_label(p,check,"/// Check if ArgType is for General Batched GEMM for "+suffix);
        output_batch_type(p,in,names,scratch);
        p.emit("s_cbranch_scc0",{regular});
        p.emit("s_branch",{general},{.comment="// General Batched GEMM, Srd initialized to 0"});
        output_batch_label(p,regular,"/// Regular SRD initialization for non-General Batched GEMM for "+suffix);
    }
    p.emit("s_mov_b64",{srd,tensor.base},{.before=std::move(before),.comment="// init SRD base address",
                                         .operands={srd_pair,base_pair}});
    if(in.has_pointer_arrays()) {
        p.emit("s_branch",{end});
        output_batch_label(p,general,"/// "+handling);
        p.emit("s_mov_b64",{srd,std::int64_t(0)},{.comment="// init SRD to 0",.operands={srd_pair}});
        output_batch_label(p,end,"/// End of handling General Batched GEMM SRD initialization");
    }
    p.emit("s_mov_b32",{tensor.srd.part(2),std::int64_t(in.buffer_oob)},
           {.operands={output_reference_register(tensor.names.srd,2),output_reference_constant(names.buffer_oob)}});
    p.emit("s_mov_b32",{tensor.srd.part(3),std::int64_t(in.srd_flags)},
           {.comment="// Set bits 127_96 in post-loop SRD",
            .operands={output_reference_register(tensor.names.srd,3),output_reference_constant(names.srd_flags)}});
}

inline void add_output_batch_displacement(ReferenceProgram& p,const OutputTensorBatchAddress& tensor,
                                          Reg scratch,std::string_view low,std::string_view high) {
    const auto lo=tensor.names.srd.empty()?ReferenceOperand{}:
        ReferenceRegister{std::string(tensor.names.srd),0,true};
    const auto hi=output_reference_register(tensor.names.srd,1);
    const auto srd_lo=tensor.srd.part(0);
    const auto srd_hi=tensor.srd.part(1);
    p.emit("s_add_u32",{srd_lo,srd_lo,scratch.part(0)},
           {.comment=std::string(low),.operands={lo,lo}});
    p.emit("s_addc_u32",{srd_hi,srd_hi,scratch.part(1)},
           {.comment=std::string(high),.operands={hi,hi}});
}

inline void scale_output_batch_displacement(ReferenceProgram& p,const OutputTensorBatchAddress& tensor,
                                            Reg scratch,Reg multiplier,std::string_view multiplier_name,
                                            Reg stride,std::string_view stride_name,std::string before={}) {
    std::ostringstream description;
    description<<"// Scale"<<tensor.tensor<<' ';
    if(multiplier_name.empty()) description<<multiplier;
    else description<<"s["<<multiplier_name<<']';
    description<<" by Stride";
    const auto mult=output_reference_register(multiplier_name);
    const auto stride_ref=output_reference_register(stride_name);
    const auto comment=description.str();
    p.emit("s_mul_hi_u32",{scratch.part(1),multiplier,stride},{.before=std::move(before),.comment=comment,.operands={{},mult,stride_ref}});
    p.emit("s_mul_i32",{scratch.part(0),multiplier,stride},{.comment=comment,.operands={{},mult,stride_ref}});
    p.emit("s_lshl_b64",{scratch,scratch,tensor.log2_bytes},
           {.comment="// scale by bpe",.operands={{},{},output_reference_register(tensor.names.log2_bytes)}});
    add_output_batch_displacement(p,tensor,scratch,"// add lo to SRD","// add hi to SRD");
}

inline constexpr std::uint32_t pointer_array_slot_displacement(std::uint32_t batch_index) {
    return batch_index*std::uint32_t{8};
}

inline void emit_output_pointer_array(ReferenceProgram& p,const OutputBatchInputs& in,
                                     const OutputBatchNames& names,const OutputTensorBatchAddress& tensor,
                                     Reg scratch) {
    const auto low=scratch.part(0);
    const auto high=scratch.part(1);
    const auto base0=tensor.names.base.empty()?ReferenceOperand{}:
        ReferenceRegister{std::string(tensor.names.base),0,true};
    p.emit("s_mul_i32",{low,std::int64_t(8),in.batch_index},
           {.comment="// Compute stride in bytes into Pointer Array",
            .operands={{},{},output_reference_register(names.batch_index)}});
    p.emit("s_add_u32",{low,low,tensor.base.part(0)},
           {.comment="// Offsetting to the location [Lower half of address]",.operands={{},{},base0}});
    p.emit("s_addc_u32",{high,tensor.base.part(1),std::int64_t(0)},
           {.comment="// Offsetting to the location [Higher half of address]",
            .operands={{},output_reference_register(tensor.names.base,1)}});
    p.emit("s_load_dwordx2",{scratch,scratch,std::int64_t(0)},
           {.comment="// Load the Matrix Address in the Pointer Array"});
    p.emit("s_waitcnt",{std::string("lgkmcnt(0)")},
           {.comment="// Wait for the Matrix Address Load from the Pointer Array"});
    add_output_batch_displacement(p,tensor,scratch,"// Offsetting within the Batch Matrix [Lower half of address]",
                                  "// Offsetting within the Batch Matrix [Higher half of address]");

    if(!in.pointer_offsets) return;
    const auto& offset_slot=tensor.tensor=='C'?in.pointer_offsets->c:in.pointer_offsets->d;
    const auto load=load_argument(offset_slot,scratch,in.pointer_offsets->advanced_kernarg);
    const auto& op=std::get<Instruction>(load.nodes().front());
    p.emit(op.opcode,{op.operands[0],op.operands[1],op.operands[2]},
           {.comment="// Load "+std::string(offset_slot.argument.name)+" from kernel args",
            .operands={{},output_reference_register(names.kernarg),HexImmediate{}}});
    p.emit("s_waitcnt",{std::string("lgkmcnt(0)")},{.comment="// Wait for Matrix Address and Batch Offset Loads"});
    add_output_batch_displacement(p,tensor,scratch,"// Add matrix address to SRD (low)",
                                  "// Add matrix address to SRD (high)");
}

inline void emit_output_batch_offset(ReferenceProgram& p,const OutputBatchInputs& in,
                                     const OutputBatchRegisters& r,const OutputBatchNames& names,
                                     const OutputTensorBatchAddress& tensor,std::string before={}) {
    const auto suffix=std::string(1,tensor.tensor);
    const std::string strided=std::string(names.label_prefix)+"StridedBatchedGemmLoad"+suffix;
    const std::string general=std::string(names.label_prefix)+"GeneralBatchedGemmLoad"+suffix;
    const std::string end=general+"_End";
    if(in.has_pointer_arrays()) {
        output_batch_split(p,in,names,r.scratch.part(1),0xfff,std::exchange(before,{}));
        p.emit("s_cmp_eq_u32",{r.scratch.part(1),std::int64_t(1)},{.comment="// GSU == 1 ?"});
        p.emit("s_cbranch_scc0",{strided});
        output_batch_type(p,in,names,r.route_scratch);
        p.emit("s_cbranch_scc1",{general});
        output_batch_label(p,strided,"/// Computing the Batch Matrix's base address for Strided Batched GEMM");
    }
    scale_output_batch_displacement(p,tensor,r.scratch,in.batch_index,names.batch_index,
                                    tensor.batch_stride,tensor.names.batch_stride,std::move(before));
    if(in.has_pointer_arrays()) {
        p.emit("s_branch",{end});
        output_batch_label(p,general,"/// Computing the Batch Matrix's base address for General Batched GEMM");
        emit_output_pointer_array(p,in,names,tensor,r.scratch);
        output_batch_label(p,end,"/// End of label GeneralBatchedGemmLoad"+suffix);
    }
}

inline OutputBatchAddresses emit_batch_output_addresses(const RoutedArguments& arguments,const OutputBatchInputs& in,
                                                        const OutputBatchRegisters& r,const OutputBatchNames& names) {
    validate_output_batch(arguments,in,r);
    const auto& f=arguments.fields;
    const OutputTensorBatchAddress c{'C',f.c,f.stride_c0,f.stride_c1,r.srd_c,r.log2_bytes_c,names.c};
    const OutputTensorBatchAddress d{'D',f.d,f.stride_d0,f.stride_d1,r.srd_d,r.log2_bytes_d,names.d};
    ReferenceProgram p;
    emit_output_batch_srd(p,in,names,d,r.scratch.part(0));
    emit_output_batch_srd(p,in,names,c,r.scratch.part(0),"\n");
    p.emit("s_mul_i32",{r.tile_index,std::int64_t(in.tile_width),in.workgroup_j},
           {.before="\n\n",.comment="// <- wg1*MT1",
            .operands={{},output_reference_constant(names.tile_width),output_reference_register(names.workgroup_j)}});
    for(const auto& tensor:{c,d}) {
        output_batch_split(p,in,names,r.scratch.part(1),0xfff);
        scale_output_batch_displacement(p,tensor,r.scratch,r.tile_index,{},tensor.tile_stride,tensor.names.tile_stride);
    }
    emit_output_batch_offset(p,in,r,names,c,"\n");
    emit_output_batch_offset(p,in,r,names,d);
    p.trailer="\n";
    return {std::move(p),r.srd_c,r.srd_d};
}

}
