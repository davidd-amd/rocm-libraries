// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "kernel.hpp"

#include <iomanip>
#include <optional>
#include <span>

namespace tensilelite::codegen {
struct ReferenceRegister {
    std::string name;
    unsigned offset=0;
    bool explicit_zero=false;
    std::optional<unsigned> offset_term{};
    bool relative_range=false;
    unsigned repeated_zero_terms=0;
};
struct HexImmediate { bool unsigned_uppercase=false; };
struct NumericBracket { bool explicit_zero=false; };
struct ReferenceConstant { std::string name; };
using ReferenceOperand=std::variant<std::monostate,ReferenceRegister,HexImmediate,NumericBracket,ReferenceConstant>;
struct ReferenceFormat {
    std::string before{},comment{};
    std::size_t comment_column=51;
    std::vector<ReferenceOperand> operands{};
    std::string instruction_modifier{};
};

struct ReferenceRelativeAlias { std::string name; unsigned offset; };
struct ReferenceAlias {
    std::string name;
    std::variant<Reg,ReferenceRelativeAlias,std::int64_t> value;
    bool hexadecimal=false;
};

struct ReferenceRenderStyle {
    std::string_view indent="";
};

struct ReferenceProgram {
    Sequence instructions;
    std::vector<ReferenceFormat> formats;
    std::string trailer{};

    void emit(std::string_view opcode,std::initializer_list<Operand> operands,ReferenceFormat format={}) {
        instructions.emit(opcode,operands);
        formats.push_back(std::move(format));
    }
    void label(std::string name,ReferenceFormat format={}) {
        instructions.label(std::move(name));
        formats.push_back(std::move(format));
    }
};

inline Reg resolve_reference_alias(std::span<const ReferenceAlias> aliases,std::string_view name) {
    unsigned offset=0;
    for(std::size_t depth=0;depth<aliases.size();++depth) {
        const auto assignment=std::ranges::find(aliases,name,&ReferenceAlias::name);
        if(assignment==aliases.end()) throw std::invalid_argument("unknown assembly register alias");
        if(const auto reg=std::get_if<Reg>(&assignment->value)) {
            reg->validate();
            if(offset>=reg->width) throw std::invalid_argument("register alias offset");
            return {reg->bank,reg->first+offset,reg->width-offset};
        }
        const auto relative=std::get_if<ReferenceRelativeAlias>(&assignment->value);
        if(!relative) throw std::invalid_argument("constant is not a register alias");
        if(relative->offset>=kPrototypeRegisterBound || offset>=kPrototypeRegisterBound-relative->offset)
            throw std::invalid_argument("register alias offset");
        offset+=relative->offset;
        name=relative->name;
    }
    throw std::invalid_argument("cyclic register alias");
}

inline void render_reference_number(std::ostream& out,std::int64_t value,bool hexadecimal=false) {
    if(hexadecimal && value < 0)
        out<<"-0x"<<std::hex<<(std::uint64_t{0}-static_cast<std::uint64_t>(value))<<std::dec;
    else if(hexadecimal)
        out<<"0x"<<std::hex<<value<<std::dec;
    else
        out<<value;
}

inline void render_reference_aliases(std::ostream& out,std::span<const ReferenceAlias> aliases) {
    for(const auto& alias:aliases) {
        out<<".set "<<alias.name<<", ";
        if(const auto reg=std::get_if<Reg>(&alias.value)) {
            reg->validate();
            out<<reg->first;
        } else if(const auto relative=std::get_if<ReferenceRelativeAlias>(&alias.value)) {
            out<<relative->name<<'+'<<relative->offset;
        } else {
            render_reference_number(out,std::get<std::int64_t>(alias.value),alias.hexadecimal);
        }
        out<<'\n';
    }
}

inline void render_reference_operand(std::ostream& out,const Operand& operand,const ReferenceOperand& format,
                                    std::span<const ReferenceAlias> aliases) {
    if(const auto symbolic=std::get_if<ReferenceRegister>(&format)) {
        const auto reg=std::get<Reg>(operand);
        reg.validate();
        const auto base=resolve_reference_alias(aliases,symbolic->name);
        const auto index=std::uint64_t{symbolic->offset}+symbolic->offset_term.value_or(0);
        if(reg.bank!=base.bank || index>=base.width || reg.first!=base.first+index ||
           reg.width>base.width-index)
            throw std::invalid_argument("symbolic spelling does not match the physical register");
        const auto lower_bound=[&] {
            out<<symbolic->name;
            if(symbolic->offset || symbolic->explicit_zero) out<<'+'<<symbolic->offset;
            for(unsigned i=0;i<symbolic->repeated_zero_terms;++i) out<<"+0";
            if(symbolic->offset_term) out<<'+'<<*symbolic->offset_term;
        };
        out<<(reg.bank==Bank::Scalar?'s':'v')<<'[';
        lower_bound();
        if(reg.width!=1) {
            out<<':';
            if(symbolic->relative_range) {
                lower_bound();
                out<<'+'<<reg.width-1;
            } else out<<symbolic->name<<'+'<<index+reg.width-1;
        }
        out<<']';
    } else if(const auto numeric=std::get_if<NumericBracket>(&format)) {
        const auto reg=std::get<Reg>(operand);
        reg.validate();
        if(reg.width!=1) throw std::invalid_argument("numeric brackets require a single register");
        out<<(reg.bank==Bank::Scalar?'s':'v')<<'['<<reg.first;
        if(numeric->explicit_zero) out<<"+0";
        out<<']';
    } else if(const auto constant=std::get_if<ReferenceConstant>(&format)) {
        const auto assignment=std::ranges::find(aliases,constant->name,&ReferenceAlias::name);
        const auto* value=assignment==aliases.end()?nullptr:std::get_if<std::int64_t>(&assignment->value);
        if(!value || *value!=std::get<std::int64_t>(operand))
            throw std::invalid_argument("symbolic spelling does not match the immediate");
        out<<constant->name;
    } else if(const auto immediate=std::get_if<HexImmediate>(&format)) {
        const auto value=std::get<std::int64_t>(operand);
        if(immediate->unsigned_uppercase)
            out<<"0x"<<std::uppercase<<std::hex<<static_cast<std::uint64_t>(value)<<std::dec<<std::nouppercase;
        else render_reference_number(out,value,true);
    } else {
        std::visit([&](const auto& value){out<<value;},operand);
    }
}

inline void render_reference_program(std::ostream& out,const ReferenceProgram& program,
    std::span<const ReferenceAlias> aliases,const ReferenceRenderStyle& style={}) {
    const auto& nodes=program.instructions.nodes();
    if(nodes.size()!=program.formats.size()) throw std::invalid_argument("reference node formatting");
    for(std::size_t index=0;index<nodes.size();++index) {
        const auto& format=program.formats[index];
        out<<format.before;
        std::ostringstream line;
        if(const auto inst=std::get_if<Instruction>(&nodes[index])) {
            line<<style.indent<<inst->opcode;
            if(format.operands.size()>inst->operands.size())
                throw std::invalid_argument("reference operand formatting");
            for(std::size_t i=0;i<inst->operands.size();++i) {
                line<<(i?", ":" ");
                render_reference_operand(line,inst->operands[i],
                    i<format.operands.size()?format.operands[i]:ReferenceOperand{},aliases);
            }
            if(!format.instruction_modifier.empty())
                line<<' '<<format.instruction_modifier;
        } else {
            line<<std::get<Label>(nodes[index]).name<<':';
        }
        const auto text=line.str();
        out<<text;
        if(!format.comment.empty())
            out<<std::string(format.comment_column>text.size()?format.comment_column-text.size():1,' ')
               <<format.comment;
        out<<'\n';
    }
    out<<program.trailer;
}

inline constexpr std::string_view reference_separator="/******************************************/\n";

inline void render_reference_banner(std::ostream& out,std::string_view caption) {
    out<<reference_separator<<"/* "<<caption<<std::string(caption.size()<39?39-caption.size():1,' ')
       <<"*/\n"<<reference_separator;
}

struct ReferenceHeader {
    std::string symbol,target;
    unsigned text_alignment=8,descriptor_alignment=6;
};
struct ReferenceConfig {
    unsigned vgprs,accumulators,sgprs,thread_tile_m,thread_tile_n,subgroup_m,subgroup_n;
    unsigned vector_width_a,vector_width_b,read_width_a,read_width_b;
    bool direct_to_lds_a,direct_to_lds_b,scalar_global_offsets;
};

inline void render_reference_header(std::ostream& out,const ReferenceHeader& header) {
    out<<'\n';
    render_reference_banner(out,"Begin Kernel");
    out<<".amdgcn_target \""<<header.target<<"\"\n.text\n"
       <<".protected "<<header.symbol<<"\n.globl "<<header.symbol<<"\n"
       <<".p2align "<<header.text_alignment<<"\n.type "<<header.symbol<<",@function\n"
       <<".section .rodata,#alloc\n.p2align "<<header.descriptor_alignment<<"\n";
}

inline void render_reference_config(std::ostream& out,const ReferenceConfig& config) {
    const auto boolean=[](bool value){return value?"True":"False";};
    out<<".text\n/* Num VGPR   ="<<config.vgprs<<" */\n"
       <<"/* Num AccVGPR="<<config.accumulators<<" */\n/* Num SGPR   ="<<config.sgprs<<" */\n\n";
    render_reference_banner(out,"Optimizations and Config:");
    out<<"/* ThreadTile= "<<config.thread_tile_m<<" x "<<config.thread_tile_n<<" */\n"
       <<"/* SubGroup= "<<config.subgroup_m<<" x "<<config.subgroup_n<<" */\n"
       <<"/* VectorWidthA="<<config.vector_width_a<<" */\n"
       <<"/* VectorWidthB="<<config.vector_width_b<<" */\n"
       <<"/* GlobalReadVectorWidthA="<<config.read_width_a<<", GlobalReadVectorWidthB="<<config.read_width_b<<" */\n"
       <<"/* DirectToLdsA="<<boolean(config.direct_to_lds_a)<<" */\n"
       <<"/* DirectToLdsB="<<boolean(config.direct_to_lds_b)<<" */\n"
       <<"/* UseSgprForGRO="<<boolean(config.scalar_global_offsets)<<" */\n";
}

struct ReferenceSection {
    std::string heading;
    std::vector<ReferenceAlias> aliases;
    ReferenceProgram program;
};
inline void render_reference_sections(std::ostream& out,std::span<const ReferenceSection> sections,
                                      const ReferenceRenderStyle& style={}) {
    std::vector<ReferenceAlias> aliases;
    for(const auto& section:sections) {
        out<<section.heading;
        render_reference_aliases(out,section.aliases);
        aliases.insert(aliases.end(),section.aliases.begin(),section.aliases.end());
        render_reference_program(out,section.program,aliases,style);
    }
}

inline std::string reference_banner(std::string_view caption) {
    std::ostringstream out;
    render_reference_banner(out,caption);
    return out.str();
}

struct KernelAssembly {
    ReferenceHeader header;
    ReferenceConfig config;
    std::string descriptor,metadata;
    std::vector<ReferenceSection> sections;
};
inline std::string render_reference_assembly(const KernelAssembly& kernel,const ReferenceRenderStyle& style={}) {
    std::ostringstream out;
    render_reference_header(out,kernel.header);
    out<<kernel.descriptor;
    render_reference_config(out,kernel.config);
    out<<kernel.metadata<<kernel.header.symbol<<":\n";
    render_reference_sections(out,kernel.sections,style);
    return out.str();
}
}
