// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "gsu-encoding.hpp"
#include "register-allocation.hpp"

namespace tensilelite::codegen {

struct WorkspaceStoreAxis {
    BatchReadBinding extent, tile_count, tile_index;
    unsigned tile_size;
};

struct WorkspaceStoreInputs {
    BatchReadBinding packed_gsu, descriptor, stride_c, stride_d;
    GsuEncoding encoding;
    std::array<WorkspaceStoreAxis,2> axes;
    BatchReadBinding accumulator_values;
    BatchReadOperand buffer_oob;
    unsigned element_bytes, pending_argument_bytes;
};

struct WorkspaceStoreRegisters {
    // M and N coordinates, C and D row offsets, and one wave64 predicate for each dimension.
    std::array<Reg,2> coordinates, row_offsets, masks;
    Reg split_count, row_delta, edge_scratch, jump_offset;
    // The interior address uses the first edge value register. Edge addresses reuse the interior values.
    Reg edge_oob, interior_values, edge_values;
};

struct WorkspaceStoreLabels {
    std::string_view final_output, partial_output, partial_factor, store_prefix, partial_end, kernel_end;
    std::array<std::string_view,2> released_scale_aliases;
};

inline void validate_workspace_store(const WorkspaceStoreInputs& in,AccumulatorRange accumulators,
                                      const WorkspaceStoreRegisters& r) {
    const auto shape=[](Reg reg,Bank bank,unsigned width) {
        reg.validate();
        if(reg.bank!=bank || reg.width!=width || (bank==Bank::Scalar && reg.first%width))
            throw std::invalid_argument("invalid workspace store register role");
    };
    for(const auto& axis:in.axes) {
        if(!std::has_single_bit(axis.tile_size))
            throw std::invalid_argument("workspace edge detection requires power-of-two tiles");
        for(const auto binding:{axis.extent,axis.tile_count,axis.tile_index}) shape(binding.reg,Bank::Scalar,1);
    }
    for(const auto reg:{in.packed_gsu.reg,in.stride_c.reg,in.stride_d.reg,r.split_count,r.row_delta,r.jump_offset})
        shape(reg,Bank::Scalar,1);
    shape(in.descriptor.reg,Bank::Scalar,4);
    for(const auto reg:{r.edge_scratch,r.masks[0],r.masks[1]}) shape(reg,Bank::Scalar,2);
    for(const auto reg:{r.coordinates[0],r.coordinates[1],r.row_offsets[0],r.row_offsets[1],r.edge_oob})
        shape(reg,Bank::Vector,1);
    in.accumulator_values.reg.validate();
    for(const auto reg:{r.interior_values,r.edge_values}) {
        shape(reg,Bank::Vector,2);
        const auto base=in.accumulator_values.reg;
        if(base.bank!=Bank::Vector || reg.first<base.first || reg.first+reg.width>base.first+base.width)
            throw std::invalid_argument("workspace values exceed accumulator vector alias");
    }
    const auto overlaps=[](Reg lhs,Reg rhs) {
        return lhs.first<rhs.first+rhs.width && rhs.first<lhs.first+lhs.width;
    };
    const std::array scalar_writes{in.descriptor.reg,r.split_count,r.row_delta,r.edge_scratch,r.jump_offset,
                                   r.masks[0],r.masks[1]};
    const std::array scalar_reads{in.packed_gsu.reg,in.stride_c.reg,in.stride_d.reg,
        in.axes[0].extent.reg,in.axes[0].tile_count.reg,in.axes[0].tile_index.reg,
        in.axes[1].extent.reg,in.axes[1].tile_count.reg,in.axes[1].tile_index.reg};
    for(const auto dest:scalar_writes)
        for(const auto input:scalar_reads)
            if(overlaps(dest,input)) throw std::invalid_argument("workspace scratch clobbers a scalar input");
    const std::array vector_roles{r.coordinates[0],r.coordinates[1],r.row_offsets[0],r.row_offsets[1],
                                   r.edge_oob,r.interior_values,r.edge_values};
    for(const auto& live:{scalar_writes,vector_roles}) {
        for(std::size_t i=0;i<live.size();++i)
            for(std::size_t j=0;j<i;++j)
                if(overlaps(live[i],live[j]))
                    throw std::invalid_argument("workspace store register roles overlap");
    }
    if(in.element_bytes!=4 || !accumulators.width || accumulators.width%2 ||
       accumulators.width>kPrototypeRegisterBound || accumulators.first>kPrototypeRegisterBound-accumulators.width)
        throw std::invalid_argument("workspace store needs pairs of 32-bit accumulators");
}

inline void emit_workspace_store_edge_check(ReferenceProgram& out,const WorkspaceStoreAxis& axis,
    Reg scratch,unsigned dimension,std::string_view target) {
    const auto axis_name=dimension==0?"M":"N (isSize1)";
    const auto index=std::to_string(dimension), tile=std::to_string(axis.tile_size);
    const auto rem=scratch.part(0), last=scratch.part(1);
    std::ostringstream register_name;
    register_name<<rem;
    emit_batch_read_instruction(out,"s_and_b32",{rem,axis.tile_size-1,axis.extent.full()},
        "// "+register_name.str()+" = s["+std::string(axis.extent.alias)+"] % "+tile,
        "\n/* Edge/NonEdge store path check ("+std::string(axis_name)+"): Size % "+tile+
        " > 0 -> Edge store; else -> NonEdge store */\n");
    emit_batch_read_instruction(out,"s_add_u32",{last,{-1,HexImmediate{}},axis.tile_count.full()});
    emit_batch_read_instruction(out,"s_cmp_ge_u32",{axis.tile_index.full(),last},
        "// wg"+index+" >= nwg"+index+"-1"+(dimension==0?" ?":""));
    emit_batch_read_instruction(out,"s_cselect_b32",{rem,rem,0},"// set rem");
    emit_batch_read_instruction(out,"s_cmpk_gt_u32",{rem,0},"// rem > 0");
    emit_batch_read_instruction(out,"s_cbranch_scc1",{target},"// jump if edges required");
}

inline void emit_workspace_store_value(ReferenceProgram& out,const BatchReadBinding& alias,
    Reg destination,AccumulatorRange accumulators,unsigned element,std::string before={}) {
    const auto word=destination.first-alias.reg.first;
    const auto src="acc"+std::to_string(accumulators.first+element);
    emit_batch_read_instruction(out,"v_accvgpr_read_b32",
        {{destination,ReferenceRegister{std::string(alias.alias),word}},BatchReadOperand{src}},
        "// copy acc to vreg["+std::to_string(element)+"]",std::move(before));
}

inline void emit_workspace_buffer_store(ReferenceProgram& out,const BatchReadBinding& descriptor,
    Reg source,Reg byte_offset,std::string before={}) {
    const auto srd=descriptor.full();
    out.emit("buffer_store_dword",{source,byte_offset,srd.value,std::int64_t{0}},{.before=std::move(before),
        .comment="// store D",.operands={{},{},srd.display},.instruction_modifier="offen offset:0"});
}

inline void emit_output_bounds_mask(ReferenceProgram& out,const std::array<Reg,2>& coordinates,
    const std::array<BatchReadBinding,2>& extents,const std::array<Reg,2>& masks,std::string before={}) {
    emit_batch_read_instruction(out,"v_cmp_lt_u32",{masks[0],coordinates[0],extents[0].full()},
        "// coord0 < size0",std::move(before));
    emit_batch_read_instruction(out,"v_cmp_lt_u32",{masks[1],coordinates[1],extents[1].full()},
        "// coord1 < size1");
    emit_batch_read_instruction(out,"s_and_b64",{masks[1],masks[0],masks[1]},"// in0 && in1");
}

inline void emit_output_masked_offset(ReferenceProgram& out,Reg byte_offset,Reg row_offset,
    Reg coordinate_m,Reg valid_lanes,Reg buffer_oob,unsigned element_shift,std::string_view tensor="D") {
    emit_batch_read_instruction(out,"v_add_lshl_u32",{byte_offset,row_offset,coordinate_m,element_shift},
        "// scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)");
    emit_batch_read_instruction(out,"v_cndmask_b32",{byte_offset,buffer_oob,byte_offset,valid_lanes},
        "// LD"+std::string(tensor)+" clip if OOB. offset");
}

inline void emit_workspace_store_masked_offset(ReferenceProgram& out,const WorkspaceStoreInputs& in,
    const WorkspaceStoreRegisters& r,Reg byte_offset,std::string before={}) {
    emit_output_bounds_mask(out,r.coordinates,{in.axes[0].extent,in.axes[1].extent},r.masks,std::move(before));
    emit_output_masked_offset(out,byte_offset,r.row_offsets[1],r.coordinates[0],r.masks[1],
                             r.edge_oob,std::countr_zero(in.element_bytes));
}

inline std::string workspace_store_batch_preamble(unsigned batch,bool edge,bool include_allocation=true,
                                                  bool beta=false,unsigned vector_width=1) {
    std::string out;
    if(batch==0 && include_allocation) {
        out=edge?"\n/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2 */\n"
                :"\n/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */\n";
    }
    out+=edge?"/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */\n"
             :"/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */\n";
    const auto row0=std::to_string(batch*2), row1=std::to_string(batch*2+1);
    const auto list=vector_width==1?"/*    (0,0,"+row0+",0:vw1); (0,0,"+row1+",0:vw1)":
        "/*    (0,0,"+std::to_string(batch)+",0:vw"+std::to_string(vector_width)+")";
    out+='\n';
    out+=reference_separator;
    out+="/* Global Write ";
    if(beta) out+="Beta ";
    if(edge) out+="Edge ";
    out+="Batch #"+std::to_string(batch)+" (d1,d0,vc1,vc0) = */\n";
    out+=list+std::string(42-list.size(),' ')+"*/\n";
    out+=reference_separator;
    out+="\n/* calc coords, apply mask, and issue loads (if necessary) */\n";
    return out;
}

inline void emit_workspace_store_batches(ReferenceProgram& out,const WorkspaceStoreInputs& in,
    AccumulatorRange accumulators,const WorkspaceStoreRegisters& r,bool edge) {
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string note={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(note),std::move(before));
    };
    const unsigned shift=std::countr_zero(in.element_bytes);
    const auto values=edge?r.edge_values:r.interior_values;
    const auto shared_offset=r.edge_values.part(0);
    const auto element_note=[](unsigned element) {
        return "/* (d1,vc1,d0,vc0)=(0,"+std::to_string(element)+",0,0) */\n";
    };
    for(unsigned batch=0;batch<accumulators.width/2;++batch) {
        const unsigned first=batch*2;
        auto before=workspace_store_batch_preamble(batch,edge);
        if(edge) {
            emit("v_mov_b32",{r.edge_oob,in.buffer_oob},{},std::move(before));
            before.clear();
            for(unsigned member=0;member<2;++member) {
                const auto element=first+member;
                auto note=element_note(element);
                if(element!=0) {
                    emit("v_add_co_u32",{r.coordinates[1],Op{"vcc"},r.coordinates[1],1},
                        "// coord1.1: coord1Vgpr += d1*sg1*VW + vc1",std::move(note));
                    emit("v_add_u32",{r.row_offsets[0],r.row_offsets[0],in.stride_c.full()},
                        "// ROWINC- Move cinRowPtr to next row","\n/* Fix for UseInitialStridesCD, emitAddressSetupCode */\n");
                    emit("v_add_u32",{r.row_offsets[1],r.row_offsets[1],in.stride_d.full()},
                        "// Move coutRowPtrD to next row");
                    note.clear();
                }
                emit_workspace_store_masked_offset(out,in,r,r.interior_values.part(member),std::move(note));
            }
        } else {
            before+=element_note(first)+element_note(first+1);
            if(first==0) {
                emit("v_add_lshl_u32",{shared_offset,r.row_offsets[1],r.coordinates[0],shift},
                    "// optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)",
                    std::move(before));
                before.clear();
            }
        }
        emit_workspace_store_value(out,in.accumulator_values,values.part(0),accumulators,first,std::move(before));
        emit_workspace_store_value(out,in.accumulator_values,values.part(1),accumulators,first+1);
        before="\n/* rC *= alpha batchElements=[(0, 0, "+std::to_string(first)+", 0), (0, 0, "+
            std::to_string(first+1)+", 0)] */\n\n/* apply mask, calc new C and issue writes */\n";
        for(unsigned member=0;member<2;++member) {
            if(!edge && first+member!=0) {
                emit("s_lshl_b32",{r.row_delta,in.stride_d.full(),shift},"// incToNextRow(1): Scale by BPE",std::move(before));
                emit("s_add_u32",{in.descriptor.word(0),in.descriptor.word(0),r.row_delta},
                    "// incToNextRow(1): gra SRD += inc(lower)");
                emit("s_addc_u32",{in.descriptor.word(1),in.descriptor.word(1),0},
                    "// incToNextRow(1): gra SRD += inc(upper)");
                before.clear();
            }
            emit_workspace_buffer_store(out,in.descriptor,values.part(member),
                edge?r.interior_values.part(member):shared_offset,std::move(before));
            before.clear();
        }
        emit("s_nop",{0},"// 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst");
    }
}

inline void emit_workspace_long_branch(ReferenceProgram& out,Reg pc,Reg offset,std::string_view target,
    std::string before={}) {
    const auto low=pc.part(0),high=pc.part(1);
    emit_batch_read_instruction(out,"s_getpc_b64",{pc},"// addr of next instr",std::move(before));
    emit_batch_read_instruction(out,"s_add_i32",{offset,target,4},"// target branch offset");
    emit_batch_read_instruction(out,"s_add_u32",{low,low,offset},"// add target branch offset");
    emit_batch_read_instruction(out,"s_addc_u32",{high,high,0},"// add high and carry");
    emit_batch_read_instruction(out,"s_setpc_b64",{pc},"// branch to "+std::string(target));
}

inline ReferenceProgram emit_workspace_store(const WorkspaceStoreInputs& in,AccumulatorRange accumulators,
    const WorkspaceStoreRegisters& r,const WorkspaceStoreLabels& labels) {
    validate_workspace_store(in,accumulators,r);
    using Op=BatchReadOperand;
    ReferenceProgram out;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string note={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(note),std::move(before));
    };
    const std::string prefix(labels.store_prefix);
    const auto edge_m=prefix+"_Else",edge_n=prefix+"_Then";
    emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// wait for "+std::to_string(in.pending_argument_bytes)+" bytes of kern args.",
         reference_banner("Global Write Elements"));
    emit("s_and_b32",{r.split_count,in.packed_gsu.full(),Op{in.encoding.count_mask,HexImmediate{}}},"// Restore GSU");
    emit("s_cmp_eq_u32",{r.split_count,1},"// GSU == 1 ?");
    emit("s_cbranch_scc1",{labels.final_output},"// branch if GSU == 1");
    std::string release;
    for(const auto alias:labels.released_scale_aliases) release+=".set "+std::string(alias)+", UNDEF\n";
    out.label(std::string(labels.partial_output),{.before=std::move(release)});
    out.label(std::string(labels.partial_factor));
    emit_workspace_store_edge_check(out,in.axes[0],r.edge_scratch,0,edge_m);
    emit_workspace_store_edge_check(out,in.axes[1],r.edge_scratch,1,edge_n);
    out.label(prefix+"_NonEdge");
    emit_workspace_store_batches(out,in,accumulators,r,false);
    emit("s_branch",{labels.partial_end},"// jump to end");
    out.label(prefix+"_NonEdgeEnd");
    out.label(edge_m);
    out.label(edge_n);
    emit_workspace_store_batches(out,in,accumulators,r,true);
    emit("s_branch",{labels.partial_end},"// jump to end");
    out.label(std::string(labels.partial_end));
    emit_workspace_long_branch(out,r.edge_scratch,r.jump_offset,labels.kernel_end);
    out.label(std::string(labels.final_output));
    return out;
}

}
