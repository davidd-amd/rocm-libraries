// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <cassert>

namespace tensilelite::test {

namespace c=tensilelite::codegen;

// Execute the scalar subset used by the grouped argument tests. Loads
// queue their results until an explicit wait publishes them.
struct Machine {
    static constexpr std::uint64_t base=0x1fffffff8;
    std::array<std::optional<std::uint32_t>,128> scalars{}, pending{};
    std::vector<std::uint32_t> memory;
    std::vector<std::pair<unsigned,unsigned>> loads;
    bool scc=false;

    std::uint64_t read(c::Reg reg) const {
        assert(reg.width<=2);
        std::uint64_t value=0;
        for (unsigned i=0;i<reg.width;++i) {
            assert(!pending.at(reg.first+i));
            value|=std::uint64_t(scalars.at(reg.first+i).value())<<(i*32);
        }
        return value;
    }
    void write(c::Reg reg,std::uint64_t value) {
        for (unsigned i=0;i<reg.width;++i) {
            assert(!pending.at(reg.first+i));
            scalars.at(reg.first+i)=static_cast<std::uint32_t>(value>>(i*32));
        }
    }
    void wait() {
        for (unsigned i=0;i<pending.size();++i) if (pending[i]) {
            scalars[i]=pending[i];
            pending[i].reset();
        }
    }
    std::string execute(const c::KernelAssembly& fragment) {
        std::vector<c::Node> nodes;
        for (const auto& section:fragment.sections) {
            if (const auto* block=std::get_if<c::ReferenceInstructions>(&section))
                nodes.insert(nodes.end(),block->sequence.nodes().begin(),block->sequence.nodes().end());
            if (const auto* label=std::get_if<c::ReferenceLabel>(&section))
                nodes.emplace_back(c::Label{std::string(label->name)});
        }
        unsigned budget=500;
        for (std::size_t pc=0;pc<nodes.size();++pc) {
            assert(budget--);
            const auto* inst=std::get_if<c::Instruction>(&nodes[pc]);
            if (!inst) continue;
            const auto& op=inst->opcode;
            const auto& args=inst->operands;
            const auto value=[&](unsigned i) -> std::uint64_t {
                if (const auto* reg=std::get_if<c::Reg>(&args.at(i))) return read(*reg);
                return std::get<std::int64_t>(args.at(i));
            };
            const auto dest=[&] { return std::get<c::Reg>(args.at(0)); };
            const auto put=[&](std::uint64_t x) { write(dest(),x); };
            if (op=="s_branch" || op=="s_cbranch_scc1") {
                if (op=="s_cbranch_scc1" && !scc) continue;
                const auto& target=std::get<std::string>(args.at(0));
                const auto label=std::find_if(nodes.begin(),nodes.end(),[&](const auto& node) {
                    const auto* l=std::get_if<c::Label>(&node);
                    return l && l->name==target;
                });
                if (label==nodes.end()) return target;
                pc=label-nodes.begin();
            } else if (op.starts_with("s_load_dword")) {
                const auto address=value(1)+value(2);
                assert(address>=base && (address-base)%4==0);
                const auto byte=address-base;
                const auto width=dest().width;
                loads.emplace_back(byte,width*4);
                for (unsigned i=0;i<width;++i) {
                    assert(!pending.at(dest().first+i));
                    pending.at(dest().first+i)=memory.at(byte/4+i);
                }
            } else if (op=="s_waitcnt") {
                assert(std::get<std::string>(args.at(0))=="lgkmcnt(0)");
                wait();
            } else if (op=="s_mov_b32" || op=="s_mov_b64") put(value(1));
            else if (op=="s_cmp_eq_u32" || op=="s_cmpk_eq_u32") scc=value(0)==value(1);
            else if (op=="s_cmp_lt_u32") scc=value(0)<value(1);
            else if (op=="s_lshr_b32") put(value(1)>>value(2));
            else if (op=="s_mul_i32") put(value(1)*value(2));
            else if (op=="s_and_b32") {
                const auto bits=value(1)&value(2);
                put(bits);
                scc=bits!=0;
            } else if (op=="s_add_u32" || op=="s_addc_u32" || op=="s_lshl2_add_u32") {
                const auto sum=(value(1)<<(op=="s_lshl2_add_u32" ? 2 : 0))+value(2)+(op=="s_addc_u32" && scc);
                put(sum);
                scc=sum>>32;
            } else if (op=="s_sub_u32") {
                const auto a=value(1), b=value(2);
                put(a-b);
                scc=a>=b;
            } else assert(false);
        }
        return {};
    }
};

} // namespace tensilelite::test
