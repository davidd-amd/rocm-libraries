// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-prefetch.hpp"
#include "register-allocation.hpp"

namespace tensilelite::codegen {

struct ReductionPack { BatchReadBinding a, b, b_high; };

struct ReductionLocalGeometry {
    std::array<unsigned,2> write_pitch, read_buffer_offset, read_buffer_elements;
    unsigned b_half_read_pitch;
    unsigned tile_label=32;
    std::array<unsigned,2> write_padding_interval{},write_padding_bytes{};
};

enum class ReductionOperandOrder { BThenA, AThenB };

struct ReductionSchedule {
    std::array<BatchReadBinding,2> staging, local_write, local_read;
    std::array<ReductionPack,2> buffers;
    AccumulatorRange accumulators;
    ReductionLocalGeometry geometry;
    ReductionOperandOrder operand_order=ReductionOperandOrder::BThenA;
};

inline std::string reduction_write_comment(unsigned tensor,unsigned access,unsigned offset,unsigned lds_bank) {
    const auto index=std::to_string(access);
    const auto formula=tensor==0?"A_0_0_"+index+"_0 = (0*LSCA)*(MT0I+PAD) + ("+index+"*LSPA)"
                                :"B_0_0_"+index+"_0 = (0*LSCB) + ("+index+"*LSPB)(*MT1J+PAD)";
    return "// lwo"+formula+" = "+std::to_string(offset)+" sync LDS"+std::to_string(lds_bank);
}

inline unsigned scalar_lds_write_offset(unsigned access,unsigned pitch,unsigned padding_interval,
                                        unsigned padding_bytes) {
    constexpr unsigned max_displacement=65535;
    auto offset=std::uint64_t{access}*pitch;
    if(offset>max_displacement || bool(padding_interval)!=bool(padding_bytes))
        throw std::invalid_argument("scalar reduction LDS displacement or padding");
    if(padding_interval) offset+=(offset/padding_interval)*padding_bytes;
    if(offset>max_displacement)
        throw std::invalid_argument("scalar reduction LDS displacement");
    return unsigned(offset);
}

inline void emit_scalar_lds_write(ReferenceProgram& out,BatchReadBinding local_write,BatchReadBinding staging,
                                  unsigned tensor,unsigned access,unsigned offset,unsigned lds_bank,std::string before) {
    const auto address=local_write.full(true);
    const auto data=staging.word(scalar_prefetch_word(access,staging.reg.width));
    out.emit(access%2?"ds_write_b16_d16_hi":"ds_write_b16",{address.value,data.value},{
        .before=std::move(before),
        .comment=reduction_write_comment(tensor,access,offset,lds_bank),
        .operands={address.display,data.display},
        .instruction_modifier="offset:"+std::to_string(offset)});
}

inline void emit_reduction_write(ReferenceProgram& out,const ReductionSchedule& schedule,
                                 unsigned tensor,unsigned access,unsigned lds_bank,std::string before={}) {
    const auto& geometry=schedule.geometry;
    const auto offset=scalar_lds_write_offset(access,geometry.write_pitch.at(tensor),
        geometry.write_padding_interval.at(tensor),geometry.write_padding_bytes.at(tensor));
    emit_scalar_lds_write(out,schedule.local_write.at(tensor),schedule.staging.at(tensor),
        tensor,access,offset,lds_bank,std::move(before));
}

inline void emit_vector_lds_write(ReferenceProgram& out,const VectorPrefetchTensor& tensor,
                                  unsigned side,unsigned access,unsigned bank,std::string before={}) {
    const auto address=tensor.local_write.full(true);
    const auto opcode=tensor.words_per_access==2 ? "ds_write_b64" : "ds_write_b128";
    const auto source=tensor.staging_access(access);
    const auto offset=tensor.lds_byte_stride*access;
    out.emit(opcode,{address.value,source.value},{
        .before=std::move(before),.comment=reduction_write_comment(side,access,offset,bank),
        .operands={address.display,source.display},.instruction_modifier="offset:"+std::to_string(offset)});
}

inline void emit_vector_lds_writes(ReferenceProgram& out,const std::array<VectorPrefetchTensor,2>& tensors) {
    for(unsigned side=0;side<tensors.size();++side) {
        const auto& tensor = tensors[side];
        tensor.validate();
        for(unsigned access=0;access<tensor.vector_offsets.reg.width;++access) {
            auto before = access == 0 ? "\n/* local write "+std::string(1,char('a'+side))+" */\n" : std::string{};
            emit_vector_lds_write(out,tensor,side,access,0,std::move(before));
        }
    }
}

inline void emit_reduction_reads(ReferenceProgram& out,const ReductionSchedule& schedule,
                                 unsigned buffer,unsigned lds_bank,std::string before_a={},
                                 std::string before_b={}) {
    const auto& pack=schedule.buffers.at(buffer);
    const auto emit=[&](std::string_view opcode,BatchReadOperand data,unsigned tensor,unsigned access,
                        unsigned offset,unsigned lro,std::string before) {
        const auto address=schedule.local_read[tensor].full(true);
        out.emit(opcode,{data.value,address.value},{
            .before=std::move(before),
            .comment="// L -> Reg lro="+std::to_string(lro)+" swapByteOffset=0 ti="
                +std::to_string(schedule.geometry.tile_label)+" vIdx=0 eIdx=0 rIdx="
                +std::to_string(access)+" oIdx=0 buffer="+std::to_string(buffer)+" iui=0 sync LDS"
                +std::to_string(lds_bank),
            .operands={data.display,address.display},
            .instruction_modifier="offset:"+std::to_string(offset)});
    };
    const auto& g=schedule.geometry;
    emit("ds_read_b64",pack.a.full(true,true),0,0,g.read_buffer_offset[0]*buffer,
         g.read_buffer_elements[0]*buffer,std::move(before_a));
    for(unsigned access=0;access<4;++access) {
        const bool high=access%2;
        const auto data=(high?pack.b_high:pack.b).word(access/2);
        emit(high?"ds_read_u16_d16_hi":"ds_read_u16",data,1,access,
             g.read_buffer_offset[1]*buffer+g.b_half_read_pitch*access,g.read_buffer_elements[1]*buffer,
             access==0?std::move(before_b):std::string{});
    }
}

inline void emit_reduction_dot(ReferenceProgram& out,BatchReadOperand a,BatchReadOperand b,
                               AccumulatorRange accumulators,
                               ReductionOperandOrder order=ReductionOperandOrder::BThenA) {
    const auto [first,width]=accumulators;
    if(width!=4 || first>kPrototypeRegisterBound-4 || first%4)
        throw std::invalid_argument("MFMA accumulator range requires four aligned AGPRs");
    const auto lo=std::to_string(first);
    const auto hi=std::to_string(first+width-1);
    const auto acc=BatchReadOperand{"acc["+lo+":"+hi+"]"};
    if(order==ReductionOperandOrder::BThenA) std::swap(a,b);
    emit_batch_read_instruction(out,"v_mfma_f32_16x16x16_f16",{acc,a,b,acc},
                                "// left value = acc["+lo+"+0:"+hi+"+0]");
}

inline void emit_reduction_pack(ReferenceProgram& out,BatchReadBinding low,BatchReadBinding high,
                                std::string before={}) {
    for(unsigned word=0;word<2;++word)
        emit_batch_read_instruction(out,"v_or_b32",{low.word(word),low.word(word),high.word(word)},
                                    "// pack two half Vgpr to one Vgpr",word?std::string{}:std::move(before));
}

inline void emit_reduction_mfma(ReferenceProgram& out,const ReductionSchedule& schedule,
                                unsigned buffer,
                                std::string before="/* pack scheduling: packAIdx:0, packBIdx:2 */\n") {
    const auto& pack=schedule.buffers.at(buffer);
    emit_reduction_pack(out,pack.b,pack.b_high,std::move(before));
    emit_batch_read_instruction(out,"s_nop",{1},"// VALU packing writes to be consumed by matrix instruction");
    const auto source=[](const BatchReadBinding& binding) {
        return BatchReadOperand{binding.reg,ReferenceRegister{std::string(binding.alias),0,true,{},true,2}};
    };
    emit_reduction_dot(out,source(pack.a),source(pack.b),schedule.accumulators,schedule.operand_order);
}

}
