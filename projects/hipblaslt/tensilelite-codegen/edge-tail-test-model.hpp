// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <map>

namespace tensilelite::test::edge_tail {

namespace c=tensilelite::codegen;
using u32=std::uint32_t;
using u64=std::uint64_t;

struct program {
    std::map<std::string_view, std::size_t> labels;
    std::vector<std::pair<const c::assembly_instruction*, const c::reference_node_style*>> instructions;

    program(std::initializer_list<const c::kernel_assembly*> fragments) {
        for (const auto* fragment:fragments) for (const auto& section:fragment->sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section))
                REQUIRE(labels.emplace(label->name, instructions.size()).second);
            if (const auto* body=std::get_if<c::reference_instructions>(&section)) {
                const auto& nodes=body->sequence.nodes();
                for (unsigned i=0;i<nodes.size();++i)
                    instructions.emplace_back(&std::get<c::assembly_instruction>(nodes[i]), &body->styles.at(i));
            }
        }
    }
};

// Execute the reachable nodes for the boundary fixtures. LDS supplies tagged
// half words in place of a workgroup simulation; MFMA records the bits it sees.
struct instruction_machine {
    std::array<u32, c::prototype_register_bound> scalars{}, vectors{};
    std::array<u32, 4> accumulators{};
    std::array<unsigned, 2> descriptors{}, loads{};
    std::vector<std::array<u64, 2>> mfma;
    bool scc=false;

    u32& reg(c::register_operand r) { return (r.bank==c::operand_bank::scalar ? scalars : vectors).at(r.first); }
    u64 read(c::register_operand r) {
        REQUIRE(r.width<=2);
        return reg(r)|(r.width==2 ? u64(reg(r.part(1)))<<32 : 0);
    }
    void write(c::register_operand r, u64 value) {
        reg(r)=static_cast<u32>(value);
        if (r.width==2) reg(r.part(1))=static_cast<u32>(value>>32);
        else REQUIRE(r.width==1);
    }

    std::string run(const program& program, std::string_view stop={}) {
        unsigned budget=384;
        for (std::size_t pc=0;;) {
            if (!stop.empty() && program.labels.at(stop)==pc) return std::string(stop);
            if (pc==program.instructions.size()) return {};
            if (budget--==0) throw std::runtime_error("boundary fixture did not finish");
            const auto [ins, style]=program.instructions.at(pc++);
            const auto& op=ins->opcode;
            const auto reg_at=[&](unsigned i) { return std::get<c::register_operand>(ins->operands.at(i)); };
            const auto text=[&](unsigned i) -> const std::string& { return std::get<std::string>(ins->operands.at(i)); };
            const auto bits=[&](unsigned i) -> u64 {
                if (const auto* r=std::get_if<c::register_operand>(&ins->operands.at(i))) return read(*r);
                return static_cast<u32>(std::get<std::int64_t>(ins->operands.at(i)));
            };
            const auto word=[&](unsigned i) { return static_cast<u32>(bits(i)); };
            const auto signed_word=[&](unsigned i) { return std::bit_cast<std::int32_t>(word(i)); };
            const auto put=[&](u64 x) { write(reg_at(0), x); };

            if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
                if ((op=="s_cbranch_scc0" && scc) || (op=="s_cbranch_scc1" && !scc)) continue;
                const auto& target=text(0);
                const auto location=program.labels.find(target);
                if (location==program.labels.end()) return target;
                pc=location->second;
            } else if (op=="s_endpgm") return op;
            else if (op=="s_getpc_b64") put(4*pc);
            else if (op=="s_setpc_b64") {
                REQUIRE(bits(0)%4==0);
                pc=bits(0)/4;
            } else if (op=="s_add_i32") {
                // Resolve the assembler's label displacement in synthetic
                // four-byte instruction slots, including the emitted +4.
                const auto target=4*program.labels.at(text(1));
                put(target-4*(pc-1)-4+word(2));
            } else if (op=="s_mov_b32" || op=="s_mov_b64") put(bits(1));
            else if (op=="s_cmov_b32") { if (scc) put(word(1)); }
            else if (op=="s_cmp_eq_u32") scc=word(0)==word(1);
            else if (op=="s_cmp_lg_u32") scc=word(0)!=word(1);
            else if (op=="s_cmp_le_u32") scc=word(0)<=word(1);
            else if (op=="s_cmp_le_i32") scc=signed_word(0)<=signed_word(1);
            else if (op=="s_lshr_b32") put(word(1)>>(word(2)&31));
            else if (op=="s_lshl_b32") put(word(1)<<(word(2)&31));
            else if (op=="s_and_b32" || op=="v_and_b32") {
                const auto result=word(1)&word(2);
                if (op=="s_and_b32") scc=result!=0;
                put(result);
            } else if (op=="v_lshrrev_b32") put(word(2)>>(word(1)&31));
            else if (op=="v_lshlrev_b32") put(word(2)<<(word(1)&31));
            else if (op=="v_lshlrev_b64") put(bits(2)<<(word(1)&63));
            else if (op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=u64(word(1))+word(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="v_add_co_u32") {
                REQUIRE(text(1)=="vcc"); // The carry is unused by this fixture.
                put(word(2)+word(3));
            } else if (op=="v_sub_u32" || op=="s_sub_u32" || op=="s_sub_i32") {
                put(word(1)-word(2)); // No following instruction consumes SCC here.
            } else if (op=="v_xor_b32") put(word(1)^word(2));
            else if (op=="v_or_b32") put(word(1)|word(2));
            else if (op=="v_cmp_ge_i32") put(signed_word(1)>=signed_word(2));
            else if (op=="v_cmp_lt_i32") put(signed_word(1)<signed_word(2));
            else if (op=="v_cndmask_b32") put(bits(bits(3)&1 ? 2 : 1));
            else if (op=="buffer_load_short_d16" || op=="buffer_load_short_d16_hi") {
                const auto descriptor=reg_at(2);
                REQUIRE((descriptor.width==4 && descriptor.bank==c::operand_bank::scalar));
                const auto tensor=std::find(descriptors.begin(), descriptors.end(), descriptor.first);
                REQUIRE(tensor!=descriptors.end());
                ++loads.at(tensor-descriptors.begin());
            } else if (op=="ds_read_b64") {
                REQUIRE(style->memory_offset.value().bytes==0);
                put(0xa004a003a002a001ull);
            } else if (op=="ds_read_u16" || op=="ds_read_u16_d16_hi") {
                const auto offset=style->memory_offset.value().bytes;
                REQUIRE((offset%64==0 && offset<=192));
                const auto data=0xb001u+offset/64;
                put(op=="ds_read_u16_d16_hi" ? data<<16 : data);
            } else if (op=="v_mfma_f32_16x16x16_f16") mfma.push_back({bits(2), bits(1)});
            else if (op=="v_accvgpr_write") {
                REQUIRE(text(0).starts_with("acc"));
                accumulators.at(std::stoul(text(0).substr(3)))=word(1);
            } else if (op!="s_setprio" && op!="s_waitcnt" && op!="s_barrier" && op!="s_nop"
                && op!="ds_write_b16" && op!="ds_write_b16_d16_hi")
                throw std::runtime_error("unmodeled reduction instruction: "+op);
        }
    }
};

template<class edit_type>
c::kernel_assembly mutate(c::kernel_assembly assembly, edit_type edit) {
    unsigned edits=0;
    for (auto& section:assembly.sections) if (auto* body=std::get_if<c::reference_instructions>(&section)) {
        c::instruction_sequence sequence;
        for (const auto& node:body->sequence.nodes()) {
            const auto& ins=std::get<c::assembly_instruction>(node);
            c::instruction_sequence replacement;
            if (edit(ins, replacement)) {
                REQUIRE(replacement.nodes().size()==1);
                sequence.append(replacement);
                ++edits;
            } else {
                // The negative fixtures alter only the chosen operation.
                switch (ins.operands.size()) {
                    case 0: sequence.emit(ins.opcode); break;
                    case 1: sequence.emit(ins.opcode, {ins.operands[0]}); break;
                    case 2: sequence.emit(ins.opcode, {ins.operands[0], ins.operands[1]}); break;
                    case 3: sequence.emit(ins.opcode, {ins.operands[0], ins.operands[1], ins.operands[2]}); break;
                    case 4: sequence.emit(ins.opcode, {ins.operands[0], ins.operands[1], ins.operands[2], ins.operands[3]}); break;
                    default: throw std::runtime_error("unsupported mutation fixture operand count");
                }
            }
        }
        body->sequence=std::move(sequence);
    }
    REQUIRE(edits>0);
    return assembly;
}

} // namespace tensilelite::test::edge_tail
