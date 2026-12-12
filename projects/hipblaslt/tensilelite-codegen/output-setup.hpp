// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gsu-encoding.hpp"
#include "output-batch-addresses.hpp"
#include "register-allocation.hpp"
#include "store-coordinates.hpp"

#include <bit>

namespace tensilelite::codegen {

enum class OutputSetupRoute { Ordinary, OptimizedNoLoad };

struct OutputEpilogueRegisters {
    BatchReadBinding address_scale,address_bias,bias_type,bias_stride;
    BatchReadBinding activation_alpha,activation_beta,activation_type;
    BatchReadBinding srd_scale,srd_bias;
};

using EpilogueArgumentFields=std::array<Slot,7>;

struct OutputArgumentInputs {
    BatchReadBinding kernarg,argument_type,packed_gsu;
    EpilogueArgumentFields ordinary,external;
    unsigned ordinary_origin;
    GsuEncoding encoding;
};

struct OutputStagingInputs {
    BatchReadBinding batch,extent_m;
    unsigned descriptor_flags,pending_argument_bytes;
    std::string_view descriptor_flags_alias;
    unsigned bias_lds_offset,scale_lds_offset,workgroup_threads;
    unsigned lds_address_base=0;
    bool inter_wave_staging=true;
};

struct OutputSetupInputs {
    OutputArgumentInputs arguments;
    StoreCoordinateInputs coordinates;
    OutputStagingInputs staging;
};

struct OutputSetupRegisters {
    OutputEpilogueRegisters epilogue;
    StoreCoordinateRegisters store;
    Reg scalar_scratch,bias_offset,scale_offset,serial_offset;
};

struct OutputSetupNames {
    std::string_view summation_end,external,external_end,skip_loads,bias_f32,bias_f16,bias_end;
    std::span<const std::string_view> released_reduction;
};

struct OutputArgumentStyle {
    bool use_store_priority=true;
    std::optional<unsigned> released_vgpr_end{};
};

struct OutputSetup {
    ReferenceProgram arguments,scale_and_bias;
    StoreCoordinates store;
    AccumulatorRange accumulators;
    Reg descriptor_c,descriptor_d;
    OutputEpilogueRegisters epilogue;
    unsigned bias_lds_offset,scale_lds_offset;
};

inline std::array<ReferenceAlias,9> output_epilogue_aliases(const OutputEpilogueRegisters& r) {
    const std::array bindings{r.address_scale,r.address_bias,r.bias_type,r.bias_stride,
        r.activation_alpha,r.activation_beta,r.activation_type,r.srd_scale,r.srd_bias};
    std::array<ReferenceAlias,bindings.size()> aliases{};
    for(std::size_t i=0;i<aliases.size();++i)
        aliases[i]={std::string(bindings[i].alias),bindings[i].reg};
    return aliases;
}

inline void emit_output_argument_group(ReferenceProgram& out,BatchReadBinding kernarg,
    std::span<const Slot> source,std::span<const ReferenceAlias> destinations,unsigned origin) {
    if(source.empty() || source.size()!=destinations.size() || source[0].offset<origin)
        throw std::invalid_argument("output argument load range");

    const auto destination=std::get<Reg>(destinations.front().value);
    const auto first=source[0].offset;
    unsigned words=0;
    for(std::size_t i=0;i<source.size();++i) {
        const auto reg=std::get<Reg>(destinations[i].value);
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.first!=destination.first+words ||
           source[i].offset!=first+4*words || bytes(source[i].argument.type)!=4*reg.width)
            throw std::invalid_argument("output argument group must cover contiguous fields and registers");
        words+=reg.width;
    }
    if(!std::has_single_bit(words) || words>8 || destination.first%std::min(words,4u)
       || kernarg.reg.bank!=Bank::Scalar || kernarg.reg.width!=2 || kernarg.reg.first%2)
        throw std::invalid_argument("output argument group load shape");
    const auto block=s(destination.first,words);
    block.validate();
    if(block.first<kernarg.reg.first+2 && kernarg.reg.first<block.first+block.width)
        throw std::invalid_argument("output argument load overlaps the source address");
    const auto offset=first-origin;
    const auto opcode=words==1?"s_load_dword":"s_load_dwordx"+std::to_string(words);
    emit_batch_read_instruction(out,opcode,{block,kernarg.full(),offset},"// "+std::to_string(offset));
}

inline ReferenceProgram emit_output_arguments(const OutputSetupInputs& in,const OutputSetupRegisters& r,
    const OutputSetupNames& names,OutputSetupRoute route,OutputArgumentStyle style={}) {
    using Op=BatchReadOperand;
    const auto optimized=route==OutputSetupRoute::OptimizedNoLoad;
    const auto aliases=output_epilogue_aliases(r.epilogue);
    const std::span<const ReferenceAlias> argument_regs(aliases.data(),7);
    std::ostringstream declarations;
    if(optimized)
        declarations<<"/* endSummation: add vgpr [0..."
                    <<style.released_vgpr_end.value_or(in.coordinates.serial.reg.first)<<") to pool */\n";
    else
        for(const auto alias:names.released_reduction) declarations<<".set "<<alias<<", UNDEF\n";
    declarations<<"/* load store sgprs */\n";
    render_reference_aliases(declarations,argument_regs);
    const auto& arg=in.arguments;
    ReferenceProgram out;
    out.label(std::string(names.summation_end),{.before=optimized?"/* Stores for OptNLL */\n":""});
    if(style.use_store_priority)
        emit_batch_read_instruction(out,"s_setprio",{0},"// optimization store");
    const auto scratch=r.scalar_scratch;
    std::string before=declarations.str();
    if(!optimized) {
        emit_batch_read_instruction(out,"s_and_b32",{scratch,arg.packed_gsu.full(),
            Op{arg.encoding.count_mask,HexImmediate{}}},"// Restore GSU",std::exchange(before,{}));
        emit_batch_read_instruction(out,"s_cmp_eq_u32",{scratch,1},"// GSU == 1 ?");
        emit_batch_read_instruction(out,"s_cbranch_scc0",{Op{names.skip_loads}},"// branch if GSU != 1");
    }
    before+="/* Check if custom structure pointer is null */\n";
    emit_batch_read_instruction(out,"s_and_b32",{scratch,arg.argument_type.full(),Op{0xff,HexImmediate{}}},
        "// mask ArgType domain (bits 8+ = TDM wave id)",std::move(before));
    emit_batch_read_instruction(out,"s_cmp_eq_u32",{scratch,2},"// ArgType == 2 ?");
    emit_batch_read_instruction(out,"s_cbranch_scc1",{Op{names.external}},"// branch if ArgType == 2");
    const auto loads=[&](const EpilogueArgumentFields& source,unsigned origin,std::size_t first,std::size_t count) {
        emit_output_argument_group(out,arg.kernarg,std::span(source).subspan(first,count),
                                   argument_regs.subspan(first,count),origin);
    };
    loads(arg.ordinary,arg.ordinary_origin,0,6);
    loads(arg.ordinary,arg.ordinary_origin,6,1);
    emit_batch_read_instruction(out,"s_branch",{Op{names.external_end}});
    out.label(std::string(names.external));
    for(std::size_t first=0;first<7;first+=2)
        loads(arg.external,0,first,std::min<std::size_t>(7-first,2));
    out.label(std::string(names.external_end));
    if(!optimized) out.label(std::string(names.skip_loads));

    std::ostringstream suffix;
    render_reference_aliases(suffix,std::span(aliases).subspan(7));
    suffix<<"\n/* Mapping of Acc register -> C Vgpr register */\n";
    if(!optimized) suffix<<'\n';
    out.trailer=suffix.str();
    return out;
}

inline void emit_output_staging_descriptor(ReferenceProgram& out,BatchReadBinding descriptor,
    BatchReadBinding address,BatchReadOperand size,BatchReadOperand flags,std::string before={}) {
    const BatchReadBinding base{s(descriptor.reg.first,2),descriptor.alias};
    const auto address_pair=address.full(true,true);
    emit_batch_read_instruction(out,"s_mov_b64",{base.full(true,true),address_pair},
        "// init SRD base address",std::move(before));
    emit_batch_read_instruction(out,"s_mov_b32",{descriptor.word(3),flags},"// Set bits 127_96 in post-loop SRD");
    emit_batch_read_instruction(out,"s_cmp_eq_u64",{address_pair,0},
        "// "+std::string(address.alias.substr(address.alias.starts_with("sgpr")?4:0))+" == 0 (null) ?");
    emit_batch_read_instruction(out,"s_cselect_b32",{descriptor.word(2),0,size},
        "// num_records = (Address == 0) ? 0 : len");
}

inline void emit_output_lds_staging(ReferenceProgram& out,const OutputSetupInputs& in,
    const OutputSetupRegisters& r,unsigned bias_bytes) {
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> operands,std::string_view comment,
                        std::string before={}) {
        emit_batch_read_instruction(out,op,operands,std::string(comment),std::move(before));
    };
    const auto scale=r.epilogue.srd_scale,bias=r.epilogue.srd_bias;
    const auto sr=r.scalar_scratch,bias_offset=r.bias_offset,scale_offset=r.scale_offset,serial_offset=r.serial_offset;
    const auto bias_data=r.store.wave,scale_data=r.store.lane_scratch;
    const auto serial=in.coordinates.serial.full(),batch=in.staging.batch.full();
    const Op word_shift{2,HexImmediate{}},bias_shift{std::countr_zero(bias_bytes),HexImmediate{}};

    emit("s_mul_i32",{sr,in.coordinates.tile_size[0],in.coordinates.tile_x.full()},"// wgp0 * MT0",
        "\n"+reference_banner("Read vector to LDS"));
    emit("v_add_u32",{serial_offset,sr,serial},"// coord 0 = wgp0 * MT0 + thread offset");
    emit("s_mul_i32",{bias.word(2),Op{bias_bytes,HexImmediate{}},bias.word(2)},"// scaled by BPE");
    emit("s_mul_i32",{sr,r.epilogue.bias_stride.full(),batch},"// Stride * WG");
    emit("v_add_u32",{bias_offset,sr,serial_offset},"// coord 0 = wgp0 * MT0 + thread offset + Stride * WG");
    emit("v_lshlrev_b32",{bias_offset,bias_shift,bias_offset},"// Global bias address scaled by BPE");
    emit("v_lshlrev_b32",{scale_offset,word_shift,serial_offset},"// Global scaleAlpha address scaled by BPE");
    emit("s_mul_i32",{sr,in.coordinates.tile_size[1],in.coordinates.tile_y.full()},"// wgp1 * MT1");
    emit("v_add_u32",{serial_offset,sr,serial},"// coord 1 = wgp1 * MT1 + thread offset");
    emit(bias_bytes==2?"buffer_load_short_d16":"buffer_load_dword",
         {bias_data,bias_offset,bias.full(),0},"// Load Bias");
    out.formats.back().instruction_modifier="offen offset:0";
    emit("buffer_load_dword",{scale_data,scale_offset,scale.full(),0},"// Load ScaleAlphaVec");
    out.formats.back().instruction_modifier="offen offset:0";
    emit("v_lshlrev_b32",{serial_offset,word_shift,serial},"// Local address scaled by BPE");
    if(in.staging.lds_address_base)
        emit("v_add_u32",{serial_offset,in.staging.lds_address_base,serial_offset},"// add lds offset");
    if(in.staging.inter_wave_staging)
        out.emit("s_barrier",{},{.comment="// wait for all global loads."});
    emit("s_waitcnt",{Op{"vmcnt(1)"}},"// wait for global load");
    if(bias_bytes==2) {
        emit("v_cvt_f32_f16",{bias_data,bias_data},"// convert to FP32");
        out.formats.back().instruction_modifier="src0_sel:WORD_0";
    }
    emit("ds_write_b32",{serial_offset,bias_data},"// store bias");
    out.formats.back().instruction_modifier="offset:"+std::to_string(in.staging.bias_lds_offset);
    const auto mask=r.epilogue.address_scale.full();
    emit("v_cmp_gt_u32",{mask,scale.word(2),0},"//  == 0 ?");
    emit("s_waitcnt",{Op{"vmcnt(0)"}},"// wait for global load");
    emit("v_cndmask_b32",{scale_data,Op{"1.0"},scale_data,mask},"// 1. mul 1 if 0");
    emit("ds_write_b32",{serial_offset,scale_data},"// store scaleAlpha");
    out.formats.back().instruction_modifier="offset:"+std::to_string(in.staging.scale_lds_offset);
}

inline ReferenceProgram emit_output_scale_and_bias(const OutputSetupInputs& in,const OutputSetupRegisters& r,
    const OutputSetupNames& names,OutputSetupRoute route) {
    using Op=BatchReadOperand;
    const auto optimized=route==OutputSetupRoute::OptimizedNoLoad;
    const auto& e=r.epilogue;
    ReferenceProgram out;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,std::string comment={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(comment));
    };
    std::ostringstream before;
    if(optimized) {
        emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt(0)"}},
            "// wait for "+std::to_string(in.staging.pending_argument_bytes)+" bytes of kern args.",
            reference_banner("Global Write Elements"));
    } else {
        const std::array aliases{ReferenceAlias{std::string(e.address_scale.alias),e.address_scale.reg},
                                 ReferenceAlias{std::string(e.srd_scale.alias),e.srd_scale.reg}};
        render_reference_aliases(before,aliases);
    }
    const auto extent=in.staging.extent_m.full();
    const Op flags{in.staging.descriptor_flags,output_reference_constant(in.staging.descriptor_flags_alias)};
    const auto sr=r.scalar_scratch;
    emit_output_staging_descriptor(out,e.srd_scale,e.address_scale,extent,flags,before.str());
    emit_batch_read_instruction(out,"s_mul_i32",{e.srd_scale.word(2),Op{4,HexImmediate{}},e.srd_scale.word(2)},
        "// ScaleAlphaVec scaled by BPE","\n");
    emit("s_add_u32",{sr,in.staging.batch.full(),Op{1,HexImmediate{}}});
    emit("s_mul_i32",{sr,e.bias_stride.full(),sr},"// stride * (wg+1)");
    emit("s_cmp_eq_u32",{sr,0},"// bias stride = 0?");
    emit("s_cselect_b32",{sr,extent,sr});
    emit_output_staging_descriptor(out,e.srd_bias,e.address_bias,sr,flags);

    out.label(std::string(names.bias_f32),{.before="\n"});
    emit("s_cmpk_lg_u32",{e.bias_type.full(),0},"// BiasType != 0");
    emit("s_cbranch_scc1",{Op{names.bias_f16}},"// Branch if true");
    emit_output_lds_staging(out,in,r,4);
    emit("s_branch",{Op{names.bias_end}},"// Branch to load bias end");
    out.label(std::string(names.bias_f16));
    emit("s_cmpk_lg_u32",{e.bias_type.full(),4},"// BiasType != 4");
    emit("s_cbranch_scc1",{Op{names.bias_end}},"// Branch if true");
    emit_output_lds_staging(out,in,r,2);
    emit("s_branch",{Op{names.bias_end}},"// Branch to load bias end");
    out.label(std::string(names.bias_end));
    if(!optimized)
        for(const auto alias:{e.address_scale.alias,e.srd_scale.alias})
            out.trailer+=".set "+std::string(alias)+", UNDEF\n";
    return out;
}

inline void validate_output_setup(const OutputBatchAddresses& descriptors,const OutputSetupInputs& in,
    const OutputSetupRegisters& r,const StoreCoordinates& coordinates) {
    const auto& e=r.epilogue;
    const std::array scalar{descriptors.c,descriptors.d,in.arguments.kernarg.reg,
        in.arguments.argument_type.reg,in.arguments.packed_gsu.reg,in.coordinates.tile_x.reg,
        in.coordinates.tile_y.reg,in.staging.batch.reg,in.staging.extent_m.reg,r.scalar_scratch,
        e.address_scale.reg,e.address_bias.reg,e.bias_type.reg,e.bias_stride.reg,e.activation_alpha.reg,
        e.activation_beta.reg,e.activation_type.reg,e.srd_scale.reg,e.srd_bias.reg};
    constexpr std::array widths{4u,4u,2u,1u,1u,1u,1u,1u,1u,1u,2u,2u,1u,1u,1u,1u,1u,4u,4u};
    const std::array vector{in.coordinates.serial.reg,coordinates.coordinates[0],coordinates.coordinates[1],
        coordinates.row_offsets[0],coordinates.row_offsets[1],r.store.wave,r.store.lane_scratch,
        r.bias_offset,r.scale_offset,r.serial_offset};
    const auto validate=[&](std::span<const Reg> regs,Bank bank,std::span<const unsigned> expected) {
        for(std::size_t i=0;i<regs.size();++i) {
            const auto reg=regs[i];
            reg.validate();
            const auto width=expected.empty()?1u:expected[i];
            if(reg.bank!=bank || reg.width!=width || reg.first%width)
                throw std::invalid_argument("output setup register shape");
            for(std::size_t j=0;j<i;++j)
                if(reg.first<regs[j].first+regs[j].width && regs[j].first<reg.first+reg.width)
                    throw std::invalid_argument("output setup live register roles overlap");
        }
    };
    validate(scalar,Bank::Scalar,widths);
    validate(vector,Bank::Vector,{});
    const auto bias=in.staging.bias_lds_offset,scale=in.staging.scale_lds_offset;
    const auto staged_bytes=std::uint64_t(in.staging.workgroup_threads)*sizeof(std::uint32_t);
    if(!staged_bytes || bias%4 || scale%4 || std::max(bias,scale)-std::min(bias,scale)<staged_bytes)
        throw std::invalid_argument("output setup LDS vector bindings overlap or misalign");
    if(coordinates.instructions.formats.empty())
        throw std::invalid_argument("output setup requires initialized store coordinates");
}

inline OutputSetup emit_output_setup(AccumulatorRange accumulators,const OutputBatchAddresses& descriptors,
    const OutputSetupInputs& in,const OutputSetupRegisters& r,const OutputSetupNames& names,OutputSetupRoute route,
    StoreCoordinates coordinates) {
    if(!accumulators.width || accumulators.width>kPrototypeRegisterBound ||
       accumulators.first>kPrototypeRegisterBound-accumulators.width)
        throw std::invalid_argument("output setup accumulator range");
    validate_output_setup(descriptors,in,r,coordinates);
    auto arguments=emit_output_arguments(in,r,names,route);
    if(route==OutputSetupRoute::OptimizedNoLoad) {
        coordinates.instructions.formats.front().before="/* computeStoreVgprs */\n";
        coordinates.instructions.trailer="\n";
    }
    return {std::move(arguments),emit_output_scale_and_bias(in,r,names,route),std::move(coordinates),accumulators,
        descriptors.c,descriptors.d,r.epilogue,in.staging.bias_lds_offset,in.staging.scale_lds_offset};
}

}
