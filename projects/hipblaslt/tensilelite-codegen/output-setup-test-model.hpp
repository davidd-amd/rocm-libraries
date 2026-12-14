// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <bit>
#include <cmath>
#include <map>
#include <tuple>

namespace tensilelite::test::output_setup {

namespace c=tensilelite::codegen;
using u32=std::uint32_t;
using u64=std::uint64_t;

inline void require(bool condition, std::string_view description) {
    if (!condition) throw std::runtime_error(std::string(description));
}

enum class event { arguments, buffer, barrier, wait, store, copy, output };
using entry=std::tuple<event, u64, unsigned>;

struct program {
    std::map<std::string_view, std::size_t> labels;
    std::vector<std::pair<const c::assembly_instruction*, const c::reference_node_style*>> instructions;

    explicit program(const c::kernel_assembly& assembly) {
        for (const auto& section:assembly.sections) {
            if (const auto* label=std::get_if<c::reference_label>(&section))
                require(labels.emplace(label->name, instructions.size()).second, "duplicate label");
            if (const auto* body=std::get_if<c::reference_instructions>(&section)) {
                require(body->sequence.nodes().size()==body->styles.size(), "missing instruction style");
                for (unsigned i=0;i<body->styles.size();++i)
                    instructions.emplace_back(&std::get<c::assembly_instruction>(body->sequence.nodes()[i]), &body->styles[i]);
            }
        }
    }
};

inline u32 f32(float value) { return std::bit_cast<u32>(value); }

// Only interprets the uniform scalar and single lane instructions used by
// these cases. A buffer read is resolved immediately and its wait is logged;
// exact instruction and hazard verification belongs to the gfx950 probe.
struct instruction_machine {
    std::array<u32, c::prototype_register_bound> scalars{}, vectors{};
    std::array<u32, 4> accumulators{};
    std::map<u64, u32> memory, lds, d_stores;
    std::vector<entry> events;
    bool scc=false, ended=false;

    u32& reg(c::register_operand r) {
        return (r.bank==c::operand_bank::scalar ? scalars : vectors).at(r.first);
    }

    u64 pair(c::register_operand r) {
        return reg(r.part(0))|(u64(reg(r.part(1)))<<32);
    }

    void pair(c::register_operand r, u64 n) {
        reg(r.part(0))=static_cast<u32>(n);
        reg(r.part(1))=static_cast<u32>(n>>32);
    }

    void run(const program& program) {
        unsigned budget=256;
        for (std::size_t pc=0;pc<program.instructions.size();) {
            require(budget--!=0, "output setup or staging did not finish");
            const auto [inst, style]=program.instructions[pc++];
            const auto& op=inst->opcode;
            const auto operand=[&](unsigned i) { return std::get<c::register_operand>(inst->operands.at(i)); };
            const auto value=[&](unsigned i) -> u32 {
                const auto& item=inst->operands.at(i);
                if (const auto* r=std::get_if<c::register_operand>(&item)) return reg(*r);
                if (const auto* n=std::get_if<std::int64_t>(&item)) return static_cast<u32>(*n);
                require(std::get<std::string>(item)=="1.0", "unexpected literal");
                return f32(1.0f);
            };
            const auto floating=[&](unsigned i) {
                if (const auto* token=std::get_if<std::string>(&inst->operands.at(i))) {
                    if (token->starts_with("0x")) return std::bit_cast<float>(static_cast<u32>(std::stoul(*token, nullptr, 16)));
                    return std::stof(*token);
                }
                return std::bit_cast<float>(value(i));
            };
            const auto put=[&](u32 n) { reg(operand(0))=n; };
            if (op=="s_branch" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1") {
                if ((op=="s_cbranch_scc0" && scc) || (op=="s_cbranch_scc1" && !scc)) continue;
                pc=program.labels.at(std::get<std::string>(inst->operands[0]));
            } else if (op=="s_setprio") require(value(0)==0, "ordinary exit priority");
            else if (op=="s_endpgm") { ended=true; return; }
            else if (op=="s_nop") require(value(0)==0, "unexpected output nop immediate");
            else if (op=="s_waitcnt") {
                const auto& wait=std::get<std::string>(inst->operands[0]);
                require(wait=="vmcnt(1)" || wait=="vmcnt(0)" || wait=="lgkmcnt(0)", "unexpected output wait");
                if (wait=="lgkmcnt(0)") continue;
                events.emplace_back(event::wait, wait=="vmcnt(1)" ? 1 : 0, 0);
            } else if (op=="s_barrier") events.emplace_back(event::barrier, 0, 0);
            else if (op=="s_mov_b32" || op=="v_mov_b32") put(value(1));
            else if (op=="s_mov_b64") pair(operand(0), pair(operand(1)));
            else if (op=="s_and_b32" || op=="v_and_b32") {
                const auto bits=value(1)&value(2);
                if (op=="s_and_b32") scc=bits!=0;
                put(bits);
            } else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_eq_u64") scc=pair(operand(0))==value(1);
            else if (op=="s_cmpk_lg_u32") scc=value(0)!=value(1);
            else if (op=="s_cselect_b32") put(value(scc ? 1 : 2));
            else if (op=="s_mul_i32" || op=="v_mul_lo_u32") put(value(1)*value(2));
            else if (op=="v_mad_u32_u24") put((value(1)&0xffffffu)*(value(2)&0xffffffu)+value(3));
            else if (op=="v_add_co_u32") put(value(2)+value(3)); // Coordinate fragments do not consume carry.
            else if (op=="s_add_u32" || op=="s_addc_u32" || op=="v_add_u32") {
                const u64 sum=u64(value(1))+value(2)+(op=="s_addc_u32" && scc);
                if (op!="v_add_u32") scc=sum>0xffffffffu;
                put(static_cast<u32>(sum));
            } else if (op=="v_lshrrev_b32") put(value(2)>>(value(1)&31));
            else if (op=="v_sub_u32") put(value(1)-value(2));
            else if (op=="s_lshl_b32") put(value(1)<<(value(2)&31));
            else if (op=="v_lshlrev_b32") put(value(2)<<(value(1)&31));
            else if (op=="v_add_lshl_u32") put((value(1)+value(2))<<(value(3)&31));
            else if (op.starts_with("s_load_dword")) {
                const auto dest=operand(0);
                const unsigned words=op=="s_load_dwordx8" ? 8 : op=="s_load_dwordx4" ? 4 : op=="s_load_dwordx2" ? 2 : 1;
                require(dest.width==words, "scalar load register width");
                const auto address=pair(operand(1))+value(2);
                events.emplace_back(event::arguments, address, 4*words);
                for (unsigned i=0;i<words;++i) reg(dest.part(i))=memory.at(address+4*i);
            } else if (op=="buffer_load_dword" || op=="buffer_load_short_d16") {
                const auto offset=style->memory_offset.value();
                const unsigned bytes=op=="buffer_load_dword" ? 4 : 2;
                require(offset.offen, "buffer reads must use the vector byte offset");
                const auto srd=operand(2);
                const u64 relative=u64(value(1))+value(3)+offset.bytes;
                const auto address=pair(srd)+relative;
                events.emplace_back(event::buffer, address, bytes);
                const auto data=relative+bytes<=reg(srd.part(2)) ? memory.at(address) : 0;
                put(bytes==2 ? (value(0)&0xffff0000u)|(data&0xffffu) : data);
            } else if (op=="v_cvt_f32_f16") {
                require(std::get<c::reference_source_word>(style->modifier.value())==c::reference_source_word::low,
                    "FP16 bias must come from the low half");
                const auto bits=value(1)&0xffffu;
                const unsigned exponent=(bits>>10)&31;
                require(exponent!=31, "fixture uses finite FP16 bias");
                const float fraction=static_cast<float>((bits&1023u)+(exponent ? 1024u : 0u));
                const auto biased_power=exponent ? static_cast<int>(exponent)-25 : -24;
                put(f32(std::ldexp(bits&0x8000u ? -fraction : fraction, biased_power)));
            } else if (op=="v_cmp_gt_u32") pair(operand(0), value(1)>value(2) ? 1 : 0);
            else if (op=="v_cndmask_b32") put(value(pair(operand(3))&1u ? 2 : 1));
            else if (op=="ds_write_b32") {
                const auto address=u64(value(0))+style->memory_offset.value().bytes;
                events.emplace_back(event::store, address, 4);
                require(lds.emplace(address, value(1)).second, "overlapping LDS stores");
            } else if (op=="ds_read_b32") put(lds.at(u64(value(1))+style->memory_offset.value().bytes));
            else if (op=="v_accvgpr_read_b32") {
                const auto& name=std::get<std::string>(inst->operands.at(1));
                require(name.starts_with("acc"), "expected explicit accumulator");
                const auto index=std::stoul(name.substr(3));
                events.emplace_back(event::copy, index, operand(0).first);
                put(accumulators.at(index));
            } else if (op=="buffer_store_dword") {
                const auto offset=style->memory_offset.value();
                require(offset.offen, "D output must use the vector byte offset");
                const auto address=pair(operand(2))+value(1)+value(3)+offset.bytes;
                events.emplace_back(event::output, address, operand(0).first);
                require(d_stores.emplace(address, value(0)).second, "overlapping D stores");
            } else if (op=="v_mul_f32") put(f32(floating(1)*floating(2)));
            else if (op=="v_add_f32") put(f32(floating(1)+floating(2)));
            else if (op=="v_fma_f32") put(f32(std::fma(floating(1), floating(2), floating(3))));
            else if (op=="v_min_f32") put(f32(std::min(floating(1), floating(2))));
            else if (op=="v_max_f32") put(f32(std::max(floating(1), floating(2))));
            else if (op=="v_exp_f32") put(f32(std::exp2(floating(1))));
            else if (op=="v_rcp_f32") put(f32(1.0f/floating(1)));
            else throw std::runtime_error("unmodeled output instruction: "+op);
        }
    }
};

} // namespace tensilelite::test::output_setup
