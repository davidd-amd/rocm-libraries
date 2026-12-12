// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "grouped-arguments.hpp"

#include <bit>
#include <optional>

namespace tensilelite::codegen {

struct BatchReadOperand {
    Operand value;
    ReferenceOperand display{};

    BatchReadOperand(Reg reg, ReferenceOperand format={}) : value(reg), display(std::move(format)) {}
    BatchReadOperand(std::int64_t immediate, ReferenceOperand format={})
        : value(immediate), display(std::move(format)) {}
    BatchReadOperand(std::string_view constant) : value(std::string(constant)) {}
};

struct BatchReadBinding {
    Reg reg;
    std::string_view alias;

    BatchReadOperand full(bool explicit_zero=false,bool relative_range=false) const {
        return {reg,ReferenceRegister{std::string(alias),0,explicit_zero,{},relative_range}};
    }

    BatchReadOperand word(unsigned word) const {
        return {reg.part(word),ReferenceRegister{std::string(alias),word,true}};
    }

    BatchReadOperand combined_zero() const {
        return {reg,ReferenceRegister{std::string(alias),0,true,0}};
    }
};

enum class BatchReadOrientation { ScaleTile, ScaleReduction };

struct BatchReadTensor {
    std::string_view matrix;
    BatchReadOrientation orientation;
    BatchReadBinding address, workgroup, leading_stride, batch_stride;
    BatchReadBinding descriptor, shadow_limit, vector_offset;
    std::optional<BatchReadBinding> scalar_offsets;
    std::array<std::pair<BatchReadBinding,BatchReadOperand>,2> extents;
    Reg lane_tile, lane_unroll;
    std::optional<Slot> matrix_byte_offset;
    unsigned tile_width, element_bytes, prepad_elements, per_read_elements;
};

struct BatchReadScratch {
    Reg split_and_address, tile_start, argument_test, vector_offset;
};

struct BatchReadInputs {
    BatchReadBinding kernarg, argument_type, batch_index, effective_k;
};

struct BatchReadPrograms {
    ReferenceProgram start_a, finish_a_start_b, finish_b_and_offsets;
    std::array<Reg,2> descriptors, vector_offsets, scalar_offsets;
};

inline std::string batch_read_lane_assignment_comments(const std::array<Reg,2>& tiles,
    const std::array<Reg,2>& unrolls,std::string_view batch_index) {
    std::ostringstream text;
    for(unsigned i=0;i<tiles.size();++i)
        text<<"/* global read addresses: tile offset assignment "<<char('a'+i)
            <<" */\n/* graTileAssignment"<<char('A'+i)<<" = "<<tiles[i]<<" */\n\n";
    for(unsigned i=0;i<unrolls.size();++i)
        text<<"/* global read addresses: unroll assignment "<<char('a'+i)
            <<" */\n/* "<<unrolls[i]<<" */\n\n";
    text<<"/* global read addresses: other free assignments */\n/* s["<<batch_index<<"] */\n\n";
    return text.str();
}

inline void emit_batch_read_instruction(ReferenceProgram& program,std::string_view opcode,
    std::initializer_list<BatchReadOperand> operands,std::string comment={},std::string before={}) {
    ReferenceFormat format{.before=std::move(before),.comment=std::move(comment)};
    for(const auto& operand:operands)
        format.operands.push_back(operand.display);
    const auto at=operands.begin();
    switch(operands.size()) {
    case 1: program.emit(opcode,{at[0].value},std::move(format)); break;
    case 2: program.emit(opcode,{at[0].value,at[1].value},std::move(format)); break;
    case 3: program.emit(opcode,{at[0].value,at[1].value,at[2].value},std::move(format)); break;
    case 4: program.emit(opcode,{at[0].value,at[1].value,at[2].value,at[3].value},std::move(format)); break;
    default: throw std::invalid_argument("batch read instruction arity");
    }
}

inline void emit_batch_read_begin(ReferenceProgram& program,const BatchReadTensor& tensor,
                                  const BatchReadScratch& scratch,std::string before) {
    using Op=BatchReadOperand;
    const auto tile=scratch.tile_start;
    const auto workgroup=tensor.workgroup.full();
    const Op width{tensor.tile_width};
    emit_batch_read_instruction(program,"s_mul_hi_u32",{tile.part(1),workgroup,width},"// WorkGroup[01] * MT",
        std::move(before));
    emit_batch_read_instruction(program,"s_mul_i32",{tile.part(0),workgroup,width},"// WorkGroup[01] * MT");
    if(tensor.orientation==BatchReadOrientation::ScaleTile) {
        const auto stride=tensor.leading_stride.full();
        emit_batch_read_instruction(program,"s_mul_hi_u32",{tile.part(1),tile.part(0),stride},
            "// tlu=0, scaled tile-offset by stride");
        emit_batch_read_instruction(program,"s_mul_i32",{tile.part(0),tile.part(0),stride},
            "// tlu=0, scaled tile-offset by stride");
    }
}

inline void emit_batch_read_finish(ReferenceProgram& program,const BatchReadTensor& tensor,
                                   const BatchReadInputs& in,const BatchReadScratch& scratch) {
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> values,std::string comment={}) {
        emit_batch_read_instruction(program,op,values,std::move(comment));
    };
    const auto tile=scratch.tile_start;
    const auto address=scratch.split_and_address;
    const auto tl=tile.part(0),th=tile.part(1),al=address.part(0),ah=address.part(1);
    const int shift=std::countr_zero(tensor.element_bytes);
    const Op prepad{std::int64_t(tensor.element_bytes)*tensor.prepad_elements};
    const auto& srd=tensor.descriptor;
    const auto& shadow=tensor.shadow_limit;
    const auto matrix=std::string(tensor.matrix);
    const auto strided="label_StridedBatchedGemmLoad"+matrix;
    const auto done=strided+"_End";
    if(tensor.orientation==BatchReadOrientation::ScaleReduction) {
        const auto stride=tensor.leading_stride.full();
        emit("s_mul_hi_u32",{ah,al,stride},"// tlu=1, scaled unroll-offset by stride");
        emit("s_mul_i32",{al,al,stride},"// tlu=1, scaled unroll-offset by stride");
    }
    emit("s_add_u32",{tl,tl,al},"// accum GsuOffset term to tilestart");
    emit("s_addc_u32",{th,th,ah},"// accum GsuOffset term to tilestart");
    emit("s_mov_b64",{shadow.full(true,true),1},"// Init tensor size");
    for(const auto& [size,stride]:tensor.extents) {
        emit("s_sub_u32",{al,size.full(),1},"// (size-1)");
        emit("s_mul_hi_u32",{ah,stride,al},"// stride x (size-1)");
        emit("s_mul_i32",{al,stride,al},"// stride x (size-1)");
        emit("s_add_u32",{shadow.word(0),shadow.word(0),al},"// sum tensor size");
        emit("s_addc_u32",{shadow.word(1),shadow.word(1),ah},"// sum tensor size");
    }
    emit("s_sub_u32",{shadow.word(0),shadow.word(0),tl},"// sub tileStart");
    emit("s_subb_u32",{shadow.word(1),shadow.word(1),th},"// sub tileStart");
    emit("s_lshl_b64",{shadow.full(),shadow.full(),shift},"// Set limit to use bytes (multiple bpe)");
    emit("s_add_u32",{shadow.word(0),shadow.word(0),prepad},"// extend limit for pre-pad");
    emit("s_addc_u32",{shadow.word(1),shadow.word(1),0},"// extend limit for pre-pad");
    emit("s_cmp_eq_u32",{shadow.word(1),0},"// are we within 2^32?");
    emit("s_cselect_b32",{srd.word(2),shadow.word(0),Op{0xffffffff,ReferenceConstant{"BufferLimit"}}},"// Move shadow to real if we are within 2^32");
    emit("s_and_b32",{scratch.argument_test,in.argument_type.full(),Op{0xff,HexImmediate{}}},
        "// mask ArgType domain (bits 8+ = TDM wave id)");
    emit("s_cmp_eq_u32",{scratch.argument_test,3},"// ArgType == 3 for General Batched GEMM");
    emit("s_cbranch_scc0",{Op{strided}});
    emit("s_mul_i32",{al,8,in.batch_index.full()},"// Compute Offset into Pointer Array");
    emit("s_cmp_eq_u32",{in.effective_k.full(),Op{0,HexImmediate{}}},
         "// Don't dereference Pointer array if SizesSum == 0");
    emit("s_cbranch_scc1",{Op{done}});
    emit("s_add_u32",{al,al,tensor.address.word(0)},"// Offsetting to the location [Lower half of address]");
    emit("s_addc_u32",{ah,tensor.address.word(1),0},"// Offsetting to the location [Higher half of address]");
    emit("s_load_dwordx2",{Op{{srd.reg.bank,srd.reg.first,2},ReferenceRegister{std::string(srd.alias)}},address,0},
        "// Load the Matrix Address in the Pointer Array");
    if(tensor.matrix_byte_offset) {
        emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// Wait for pointer-array SRD load before reusing base SGPR");
        const auto load=load_argument(*tensor.matrix_byte_offset,address,in.kernarg.reg);
        const auto& offset_load=std::get<Instruction>(load.nodes().front());
        emit(offset_load.opcode,{address,in.kernarg.full(),Op{std::get<std::int64_t>(offset_load.operands[2]),HexImmediate{}}},
            "// Load batchOffset"+matrix+" from kernel args");
        emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// Wait for Matrix Address and Batch Offset Loads");
        emit("s_add_u32",{srd.word(0),srd.word(0),al},"// Add batch offset to "+matrix+" address (low)");
        emit("s_addc_u32",{srd.word(1),srd.word(1),ah},"// Add batch offset to "+matrix+" address (high)");
    } else {
        emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// Wait for the Matrix Address Load from the Pointer Array");
    }
    emit("s_sub_u32",{srd.word(0),srd.word(0),prepad},"// pre-pad to make room for possible pointer shift");
    emit("s_subb_u32",{srd.word(1),srd.word(1),0},"// pre-pad to make room for possible pointer shift");
    emit("s_lshl_b64",{tile,tile,shift},"// tileStart (multiple bpe)");
    emit("s_add_u32",{srd.word(0),tl,srd.word(0)},"// SRD base = Address+ tileStart0");
    emit("s_addc_u32",{srd.word(1),th,srd.word(1)},"// SRD base = Address+ tileStart1");
    emit("s_branch",{Op{done}});
    program.label(strided,{.comment="/// Computing the Batch Matrix's base address for Strided Batched GEMM",
                          .comment_column=strided.size()+3});
    emit("s_mul_hi_u32",{ah,tensor.batch_stride.full(),in.batch_index.full()},"// Stride*WG");
    emit("s_mul_i32",{al,tensor.batch_stride.full(),in.batch_index.full()},"// Stride*WG");
    emit("s_add_u32",{tl,tl,al},"// accum wg term to tilestart");
    emit("s_addc_u32",{th,th,ah},"// accum wg term to tilestart");
    emit("s_lshl_b64",{tile,tile,shift},"// tileStart (multiple bpe)");
    emit("s_add_u32",{srd.word(0),tensor.address.word(0),tl},"// SRD base = Address+ tileStart0");
    emit("s_addc_u32",{srd.word(1),tensor.address.word(1),th},"// SRD base = Address+ tileStart1");
    program.label(done,{.comment="/// End Computing the Batch Matrix's base address for Strided Batched",
                        .comment_column=done.size()+3});
    emit("s_mov_b32",{srd.word(3),Op{0x20000,ReferenceConstant{"Srd127_96"}}},"// Set bits 127_96 in SRD");
}

inline void emit_batch_read_offsets(ReferenceProgram& program,const BatchReadTensor& tensor,
                                    const BatchReadScratch& scratch,std::string before) {
    using Op=BatchReadOperand;
    constexpr std::string_view separator="/* ============================================================= */\n";
    const bool scale_tile=tensor.orientation==BatchReadOrientation::ScaleTile;
    const char suffix=scale_tile?'a':'b';
    const auto multiplied=scale_tile?tensor.lane_tile:tensor.lane_unroll;
    const auto other=scale_tile?tensor.lane_unroll:tensor.lane_tile;
    const auto stride=tensor.leading_stride.full();
    const int bpe_shift=std::countr_zero(tensor.element_bytes);
    before+="\n/* global read addresses: final offsets ";
    before+=suffix;
    before+=" */\n";
    before+=separator;
    const auto& destination=tensor.vector_offset;
    if(multiplied.width!=1 && multiplied.width!=destination.reg.width)
        throw std::invalid_argument("batch read offset count must match the lane offsets");
    for(unsigned word=0;word<destination.reg.width;++word) {
        const auto input=multiplied.part(multiplied.width==1?0:word);
        const auto offset=Op{destination.reg.part(word),ReferenceRegister{std::string(destination.alias),word,true,0}};
        const auto shift=destination.word(word);
        emit_batch_read_instruction(program,"v_mul_lo_u32",{scratch.vector_offset,stride,Op{input,NumericBracket{}}},
            "// mul d1 lower",std::move(before));
        before.clear();
        emit_batch_read_instruction(program,"v_add_co_u32",
            {offset,Op{"vcc"},Op{other,NumericBracket{}},Op{scratch.vector_offset,NumericBracket{true}}},"// accumulate K lower");
        emit_batch_read_instruction(program,"v_add_u32",{offset,Op{tensor.prepad_elements,HexImmediate{}},offset},
            "// add prepad for pointer shift");
        emit_batch_read_instruction(program,"v_lshlrev_b32",{shift,bpe_shift,shift},"//  (multiple bpe)");
    }
    const auto scalar_count=tensor.scalar_offsets?tensor.scalar_offsets->reg.width:0;
    for(unsigned word=0;word<scalar_count;++word) {
        const auto scalar=tensor.scalar_offsets->word(word);
        const std::int64_t elements=std::int64_t(tensor.per_read_elements)*(word+1);
        emit_batch_read_instruction(program,"s_mul_i32",{scalar,stride,elements},scale_tile
            ?"// compute offset diff (scaled tileDim)":"// compute offset diff (scaled unrollDim)");
        emit_batch_read_instruction(program,"s_lshl_b32",{scalar,scalar,bpe_shift},"//  (multiple bpe)");
    }
}

inline BatchReadPrograms emit_batch_read_regions(const BatchReadTensor& a,const BatchReadTensor& b,
    const BatchReadInputs& inputs,const BatchReadScratch& scratch,std::string headline) {
    for(const auto* tensor:{&a,&b})
        if((tensor->element_bytes!=2 && tensor->element_bytes!=4) || !tensor->tile_width ||
           !tensor->per_read_elements || !tensor->scalar_offsets ||
           tensor->descriptor.reg.width!=4 || tensor->shadow_limit.reg.width!=2)
            throw std::invalid_argument("batch read tensor shape");
    if(scratch.split_and_address.width!=2 || scratch.tile_start.width!=2)
        throw std::invalid_argument("batch read scratch must have paired scalar registers");
    BatchReadPrograms result{{},{},{},{a.descriptor.reg,b.descriptor.reg},
        {a.vector_offset.reg,b.vector_offset.reg},{a.scalar_offsets->reg,b.scalar_offsets->reg}};
    emit_batch_read_begin(result.start_a,a,scratch,std::move(headline));
    emit_batch_read_finish(result.finish_a_start_b,a,inputs,scratch);
    emit_batch_read_begin(result.finish_a_start_b,b,scratch,
        "\n/* global read addresses: addresses b */\n/* max read offset = size[n] * stride[n-1] */\n");
    emit_batch_read_finish(result.finish_b_and_offsets,b,inputs,scratch);
    emit_batch_read_offsets(result.finish_b_and_offsets,a,scratch,{});
    constexpr std::string_view separator="/* ============================================================= */\n";
    emit_batch_read_offsets(result.finish_b_and_offsets,b,scratch,std::string(separator));
    result.finish_b_and_offsets.trailer=std::string(separator)+"\n";
    return result;
}

}
