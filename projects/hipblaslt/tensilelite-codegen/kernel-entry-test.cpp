// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-entry.hpp"

#include <cassert>
#include <map>
#include <optional>

namespace {
namespace cg=tensilelite::codegen;

struct ScalarState {
    std::array<std::optional<std::uint32_t>,cg::kPrototypeRegisterBound> registers{};
    std::map<std::uint64_t,std::uint32_t> memory;
    bool scc=false;

    std::uint32_t read(const cg::Operand& value) const {
        if(const auto* reg=std::get_if<cg::Reg>(&value))
            return registers.at(reg->first).value();
        return std::get<std::int64_t>(value);
    }

    void write(const cg::Operand& to,std::uint32_t value) {
        registers.at(std::get<cg::Reg>(to).first)=value;
    }

    void run(const cg::Sequence& program,std::string_view start={}) {
        const auto& nodes=program.nodes();
        std::map<std::string,std::size_t> labels;
        for(std::size_t i=0;i<nodes.size();++i)
            if(const auto* label=std::get_if<cg::Label>(&nodes[i]))
                assert(labels.emplace(label->name,i).second);
        for(std::size_t i=start.empty()?0:labels.at(std::string(start));i<nodes.size();++i) {
            const auto* inst=std::get_if<cg::Instruction>(&nodes[i]);
            if(!inst) continue;
            const auto& op=inst->opcode;
            const auto& args=inst->operands;
            if(op.starts_with("s_load_dword")) {
                const auto dst=std::get<cg::Reg>(args[0]);
                const auto base=std::get<cg::Reg>(args[1]);
                const auto address=std::uint64_t(read(base.part(1)))<<32 | read(base.part(0));
                for(unsigned word=0;word<dst.width;++word)
                    write(dst.part(word),memory.at(address+read(args[2])+word*4));
            } else if(op=="s_lshr_b32") {
                write(args[0],read(args[1])>>read(args[2]));
            } else if(op=="s_and_b32") {
                const auto value=read(args[1])&read(args[2]);
                write(args[0],value);
                scc=value!=0;
            } else if(op=="s_cmp_eq_u32") {
                scc=read(args[0])==read(args[1]);
            } else if(op=="s_branch" || (op=="s_cbranch_scc0" && !scc) || (op=="s_cbranch_scc1" && scc)) {
                i=labels.at(std::get<std::string>(args[0]));
            } else if(op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(read(args[1]))+read(args[2])+(op=="s_addc_u32" && scc);
                write(args[0],std::uint32_t(sum));
                scc=sum>>32;
            } else if(op=="s_mov_b64") {
                const auto dst=std::get<cg::Reg>(args[0]),src=std::get<cg::Reg>(args[1]);
                const auto lo=read(src.part(0)),hi=read(src.part(1));
                write(dst.part(0),lo);
                write(dst.part(1),hi);
            } else if(op=="s_mov_b32" && std::holds_alternative<cg::Reg>(args[0])) {
                write(args[0],read(args[1]));
            } else {
                assert(op=="s_waitcnt" || op=="s_cbranch_scc0" || op=="s_cbranch_scc1" ||
                       op=="s_setprio" || op=="s_mov_b32" || op=="v_mov_b32" || op=="s_nop");
            }
        }
    }
};

void check_join(const cg::KernelEntry& entry,const cg::KernelEntryInputs& in,
                const cg::KernelEntryRegisters& r) {
    cg::Sequence program;
    program.append(entry.ordinary.instructions);
    program.append(entry.preload.instructions);
    program.append(entry.common.instructions);
    const auto& bindings=entry.bindings;
    for(unsigned form=0;form<4;++form) {
        constexpr std::uint64_t kernarg=0x1fffffff8;
        constexpr std::uint64_t grouped_args=0x478649288;
        const bool grouped=form!=entry.routes.inline_form && form!=entry.routes.pointer_array_form;
        for(const bool preload:{false,true}) {
            ScalarState state;
            state.write(r.kernarg.part(0),std::uint32_t(kernarg));
            state.write(r.kernarg.part(1),kernarg>>32);
            for(unsigned i=0;i<3;++i) state.write(r.incoming_workgroups.part(i),9+i);
            const std::array header{(form<<30)|17,0xabcd4321u,90u,94u};
            for(unsigned i=0;i<header.size();++i)
                state.memory.emplace(kernarg+in.header_offsets[i],header[i]);
            for(unsigned i=0;i<r.payload.width;++i)
                state.memory.emplace(kernarg+in.header_bytes+i*4,100+i);
            if(grouped) {
                state.memory.at(kernarg+in.header_bytes)=std::uint32_t(grouped_args);
                state.memory.at(kernarg+in.header_bytes+4)=grouped_args>>32;
            }
            if(preload)
                for(unsigned i=0;i<in.preload_length;++i)
                    state.write(r.preloaded_words.part(i),state.memory.at(kernarg+i*4));

            state.run(program,preload?in.labels.preload_start:"");
            assert(state.read(bindings.decoded_type)==form && state.read(bindings.argument_type)==form);
            assert(state.read(bindings.gemm_count)==17 && state.read(bindings.packed)==header[1]);
            assert(state.read(bindings.wgm)==header[2] && state.read(bindings.num_workgroups)==header[3]);
            assert(state.read(r.stagger)==0xabcd && state.read(bindings.split_config)==0x4321);
            for(unsigned i=0;i<3;++i) assert(state.read(bindings.workgroups.part(i))==9+i);
            const auto expected_base=grouped?grouped_args:kernarg+in.header_bytes;
            assert(state.read(bindings.kernarg.part(0))==std::uint32_t(expected_base));
            assert(state.read(bindings.kernarg.part(1))==expected_base>>32);
            for(unsigned i=0;!grouped && i<r.payload.width;++i)
                assert(state.read(r.payload.part(i))==100+i);
        }
    }
}
}

int main() {
    const auto pinned=cg::k0::entry_inputs();
    const auto registers=cg::k0::entry_registers;
    auto mock=pinned;
    mock.aliases={};
    mock.alternate_offset=0xe0;
    mock.preload_label_offset=0xe0;
    mock.lds_bytes=256;
    mock.labels.join="mock_join";
    mock.labels.multi_gemm="mock_multi_gemm";
    auto mock_registers=registers;
    mock_registers.decoded_type=cg::s(17);
    mock_registers.gemm_count=cg::s(18);
    const auto entry=cg::emit_kernel_entry(mock,mock_registers);
    assert(cg::ordinary_entry_bytes(entry.ordinary)==mock.alternate_offset);
    assert(entry.bindings.decoded_type.first==17 && entry.bindings.gemm_count.first==18);
    assert(entry.routes.grouped=="mock_multi_gemm");
    const auto& dispatch=entry.ordinary_dispatch.instructions.nodes();
    assert(std::get<std::string>(std::get<cg::Instruction>(dispatch.at(3)).operands.at(0))==entry.routes.grouped);
    check_join(entry,mock,mock_registers);
    const auto exact=cg::emit_kernel_entry(pinned,registers);
    assert(cg::ordinary_entry_bytes(exact.ordinary)==pinned.alternate_offset+4);
    check_join(exact,pinned,registers);

    const auto rejected=[&](const auto& inputs,const auto& regs) {
        try {
            cg::emit_kernel_entry(inputs,regs);
            return false;
        } catch(const std::invalid_argument&) {
            return true;
        }
    };
    mock.alternate_offset=10;
    assert(rejected(mock,mock_registers));
    mock.alternate_offset=pinned.alternate_offset;
    mock.preload_label_offset=pinned.preload_label_offset;
    mock_registers.decoded_type=mock_registers.preloaded_words.part(0);
    assert(rejected(mock,mock_registers));
    mock_registers=registers;
    mock_registers.workgroups=mock_registers.incoming_workgroups;
    assert(rejected(mock,mock_registers));
    mock_registers=registers;
    mock_registers.wgm=mock_registers.preloaded_words.part(3);
    assert(rejected(mock,mock_registers));
    mock.preload_offset=1;
    assert(rejected(mock,registers));
}
