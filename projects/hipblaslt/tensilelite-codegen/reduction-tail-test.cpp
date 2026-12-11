// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reduction-tail.hpp"
#include "reduction-no-load.hpp"

#include <cassert>

namespace codegen=tensilelite::codegen;

namespace {
const codegen::Instruction& instruction(const codegen::ReferenceProgram& program,std::size_t index,
                                         std::string_view opcode) {
    const auto& result=std::get<codegen::Instruction>(program.instructions.nodes().at(index));
    assert(result.opcode==opcode);
    return result;
}

void check_register(const codegen::Operand& operand,codegen::Reg expected) {
    const auto actual=std::get<codegen::Reg>(operand);
    assert(actual.bank==expected.bank && actual.first==expected.first && actual.width==expected.width);
}

void check_rejected(const auto& operation) {
    try {
        operation();
    } catch(const std::invalid_argument&) {
        return;
    }
    assert(false && "invalid reduction inputs were accepted");
}

void check_tail_schedule() {
    const auto names=codegen::k0::reduction_tail_names();
    auto regs=codegen::k0::reduction_tail_registers({0,4});
    regs.loop_count=codegen::s(31);
    regs.local_increments=codegen::s(32);
    regs.a.write_pitch=32;
    const auto programs=codegen::emit_reduction_tail(regs,names);
    const auto& guard=programs.guard;
    assert(guard.instructions.nodes().size()==3);
    const auto& compare=instruction(guard,0,"s_cmp_eq_u32");
    check_register(compare.operands[0],codegen::s(31));
    assert(std::get<std::int64_t>(compare.operands[1])==0);
    check_register(instruction(guard,1,"s_mov_b32").operands[0],codegen::s(32));
    assert(std::get<std::string>(instruction(guard,2,"s_cbranch_scc1").operands[0])==names.skip_loop);

    const auto& loads=programs.loads;
    assert(loads.formats.at(11).instruction_modifier=="offset:32");
    assert(loads.formats.at(12).instruction_modifier=="offset:64");
    assert(loads.formats.at(13).instruction_modifier=="offset:96");

    unsigned matrix_steps=0, mask_steps=0, merge_steps=0;
    for(const auto& node:programs.macs.instructions.nodes()) {
        const auto* op=std::get_if<codegen::Instruction>(&node);
        if(!op) continue;
        if(op->opcode=="v_cndmask_b32") ++mask_steps;
        if(op->opcode=="v_or_b32") ++merge_steps;
        if(op->opcode=="v_mfma_f32_16x16x16_f16") {
            ++matrix_steps;
            check_register(op->operands[1],codegen::v(10,2));
            check_register(op->operands[2],codegen::v(6,2));
        }
    }
    assert(matrix_steps==1 && mask_steps==8 && merge_steps==2);

    auto invalid=regs;
    invalid.edge_mask=codegen::s(71,2);
    check_rejected([&]{ (void)codegen::emit_reduction_tail(invalid,names); });
    invalid=regs;
    invalid.local_increments=invalid.loop_count;
    check_rejected([&]{ (void)codegen::emit_reduction_tail(invalid,names); });
}

struct MaskCase {
    unsigned serial,remaining_k,summation_size;
    std::array<std::uint64_t,2> expected;
};

std::array<std::uint64_t,2> evaluate_masks(const codegen::ReferenceProgram& masks,
                                          const codegen::TailReductionRegisters& regs,
                                          const codegen::TailReductionNames& names,const MaskCase& input) {
    std::array<std::uint32_t,codegen::kPrototypeRegisterBound> vgpr{},sgpr{};
    const auto reg=[&](codegen::Reg role)->std::uint32_t& {
        return (role.bank==codegen::Bank::Vector?vgpr:sgpr).at(role.first);
    };
    const auto read=[&](const codegen::Operand& operand) {
        if(const auto* role=std::get_if<codegen::Reg>(&operand)) return reg(*role);
        return static_cast<std::uint32_t>(std::get<std::int64_t>(operand));
    };
    const auto read_pair=[&](codegen::Reg role) {
        return std::uint64_t(reg(role.part(0))) | (std::uint64_t(reg(role.part(1)))<<32);
    };
    const auto write_pair=[&](codegen::Reg role,std::uint64_t value) {
        reg(role.part(0))=static_cast<std::uint32_t>(value);
        reg(role.part(1))=static_cast<std::uint32_t>(value>>32);
    };
    reg(regs.serial)=input.serial;
    reg(regs.loop_count)=input.remaining_k;
    reg(regs.summation_size)=input.summation_size;
    write_pair(regs.a.values,0x4444333322221111);
    write_pair(regs.b.values,0x8888777766665555);
    bool scalar_equal=false;
    for(const auto& node:masks.instructions.nodes()) {
        const auto* op=std::get_if<codegen::Instruction>(&node);
        if(!op) continue;
        const auto& a=op->operands;
        if(op->opcode=="s_cbranch_scc1") {
            assert(std::get<std::string>(a[0])==names.mask_done);
            if(scalar_equal) break;
            continue;
        }
        const auto destination=std::get<codegen::Reg>(a[0]);
        if(op->opcode=="s_cmp_eq_u32") scalar_equal=read(a[0])==read(a[1]);
        else if(op->opcode=="v_and_b32" || op->opcode=="s_and_b32") reg(destination)=read(a[1])&read(a[2]);
        else if(op->opcode=="v_lshrrev_b32") reg(destination)=read(a[2])>>(read(a[1])&31u);
        else if(op->opcode=="v_lshlrev_b32") reg(destination)=read(a[2])<<(read(a[1])&31u);
        else if(op->opcode=="s_lshl_b32") reg(destination)=read(a[1])<<(read(a[2])&31u);
        else if(op->opcode=="v_sub_u32" || op->opcode=="s_sub_u32") reg(destination)=read(a[1])-read(a[2]);
        else if(op->opcode=="v_cmp_ge_i32") reg(destination)=std::int32_t(read(a[1]))>=std::int32_t(read(a[2]));
        else if(op->opcode=="v_cmp_lt_i32") reg(destination)=std::int32_t(read(a[1]))<std::int32_t(read(a[2]));
        else if(op->opcode=="v_cndmask_b32") reg(destination)=read(a[3])?read(a[2]):read(a[1]);
        else if(op->opcode=="v_lshlrev_b64")
            write_pair(destination,read_pair(std::get<codegen::Reg>(a[2]))<<(read(a[1])&63u));
        else throw std::logic_error("unexpected tail mask instruction");
    }
    return {read_pair(regs.a.values),read_pair(regs.b.values)};
}

void check_tail_values() {
    const auto regs=codegen::k0::reduction_tail_registers({0,4});
    const auto names=codegen::k0::reduction_tail_names();
    codegen::ReferenceProgram masks;
    codegen::emit_tail_masks(masks,regs,names);
    constexpr std::array cases{
        MaskCase{0,2,2,{0x2222111100000000,0x6666555500000000}},
        MaskCase{16,7,7,{0x3333222211110000,0x7777666655550000}},
        MaskCase{16,3,3,{0,0}},
        MaskCase{0,0,0,{0,0}},
        MaskCase{63,16,16,{0x4444333322221111,0x8888777766665555}},
    };
    for(const auto& input:cases)
        assert(evaluate_masks(masks,regs,names,input)==input.expected);
}

void check_remapped_schedule() {
    const codegen::ReductionSchedule schedule{
        {{{codegen::v(30,4),"stage_a"},{codegen::v(34,4),"stage_b"}}},
        {{{codegen::v(7),"write_a"},{codegen::v(8),"write_b"}}},
        {{{codegen::v(9),"read_a"},{codegen::v(10),"read_b"}}},
        {{{{codegen::v(44,2),"packed_a0"},{codegen::v(46,2),"packed_b0"},{codegen::v(48,2),"high_b0"}},
          {{codegen::v(60,2),"packed_a1"},{codegen::v(62,2),"packed_b1"},{codegen::v(64,2),"high_b1"}}}},
        {12,4},{{48,96},{48,192},{24,32},16}};

    codegen::ReferenceProgram writes;
    codegen::emit_reduction_write(writes,schedule,0,1,1);
    codegen::emit_reduction_write(writes,schedule,1,3,0);
    const auto& write_a=instruction(writes,0,"ds_write_b16_d16_hi");
    check_register(write_a.operands[0],codegen::v(7));
    check_register(write_a.operands[1],codegen::v(32));
    const auto& write_b=instruction(writes,1,"ds_write_b16_d16_hi");
    check_register(write_b.operands[0],codegen::v(8));
    check_register(write_b.operands[1],codegen::v(37));
    assert(writes.formats[0].instruction_modifier=="offset:48");
    assert(writes.formats[1].instruction_modifier=="offset:288");

    codegen::ReferenceProgram reads;
    codegen::emit_reduction_reads(reads,schedule,1,1);
    const auto& read_a=instruction(reads,0,"ds_read_b64");
    check_register(read_a.operands[0],codegen::v(60,2));
    check_register(read_a.operands[1],codegen::v(9));
    assert(reads.formats[0].instruction_modifier=="offset:48");
    constexpr std::array b_destinations{62u,64u,63u,65u};
    constexpr std::array b_offsets{"offset:192","offset:208","offset:224","offset:240"};
    for(std::size_t i=0;i<b_destinations.size();++i) {
        const auto& read_b=instruction(reads,i+1,i%2?"ds_read_u16_d16_hi":"ds_read_u16");
        check_register(read_b.operands[0],codegen::v(b_destinations[i]));
        check_register(read_b.operands[1],codegen::v(10));
        assert(reads.formats[i+1].instruction_modifier==b_offsets[i]);
    }
    assert(reads.instructions.nodes().size()==5);

    codegen::ReferenceProgram matrix;
    codegen::emit_reduction_mfma(matrix,schedule,1);
    check_register(instruction(matrix,0,"v_or_b32").operands[2],codegen::v(64));
    check_register(instruction(matrix,1,"v_or_b32").operands[2],codegen::v(65));
    (void)instruction(matrix,2,"s_nop");
    const auto& mfma=instruction(matrix,3,"v_mfma_f32_16x16x16_f16");
    assert(std::get<std::string>(mfma.operands[0])=="acc[12:15]");
    assert(std::get<std::string>(mfma.operands[3])=="acc[12:15]");
    check_register(mfma.operands[1],codegen::v(62,2));
    check_register(mfma.operands[2],codegen::v(60,2));

    const auto& bindings=schedule.buffers[1];
    std::array aliases{codegen::ReferenceAlias{std::string(bindings.a.alias),bindings.a.reg},
                       codegen::ReferenceAlias{std::string(bindings.b.alias),bindings.b.reg},
                       codegen::ReferenceAlias{std::string(bindings.b_high.alias),bindings.b_high.reg},
                       codegen::ReferenceAlias{"read_a",schedule.local_read[0].reg},
                       codegen::ReferenceAlias{"read_b",schedule.local_read[1].reg}};
    std::ostringstream output;
    codegen::render_reference_program(output,reads,aliases);
    codegen::render_reference_program(output,matrix,aliases);
    assert(output.str().find("ds_read_b64 v[packed_a1+0:packed_a1+0+1], v[read_a+0] offset:48")!=
           std::string::npos);
    assert(output.str().find("v[packed_b1+0+0+0:packed_b1+0+0+0+1], v[packed_a1+0+0+0:packed_a1+0+0+0+1]")!=
           std::string::npos);
    aliases[1].value=codegen::v(68,2);
    check_rejected([&]{codegen::render_reference_program(output,matrix,aliases);});
    auto invalid=schedule;
    invalid.accumulators.first=13;
    check_rejected([&]{codegen::emit_reduction_mfma(matrix,invalid,1);});
}

unsigned first_prefetch_loads(const codegen::ReferenceProgram& prefetch,unsigned loop_iterations,
                              std::string_view shadow_label) {
    bool equal=false;
    unsigned loads=0;
    for(const auto& node:prefetch.instructions.nodes()) {
        const auto& op=std::get<codegen::Instruction>(node);
        if(op.opcode=="s_cmp_eq_u32") {
            equal=loop_iterations==std::get<std::int64_t>(op.operands[1]);
        } else if(op.opcode=="s_cbranch_scc1") {
            assert(std::get<std::string>(op.operands[0])==shadow_label);
            if(equal) return loads;
        } else if(op.opcode=="buffer_load_short_d16" || op.opcode=="buffer_load_short_d16_hi") {
            ++loads;
        } else if(op.opcode!="s_setprio") {
            throw std::logic_error("unexpected prefetch instruction");
        }
    }
    return loads;
}

void check_first_prefetch() {
    const std::array tensors{
        codegen::PrefetchTensor{{codegen::v(70,4),"prefetch_stage_a"},{codegen::v(14),"global_a"},
                               {codegen::s(52,4),"descriptor_a"},{codegen::s(60,3),"scalar_a"}},
        codegen::PrefetchTensor{{codegen::v(74,4),"prefetch_stage_b"},{codegen::v(15),"global_b"},
                               {codegen::s(56,4),"descriptor_b"},{codegen::s(63,3),"scalar_b"}},
    };
    constexpr std::string_view shadow_label="mock_shadow_start";
    constexpr codegen::BatchReadBinding loop_count{codegen::s(41),"prefetch_remaining"};
    const auto prefetch=codegen::emit_first_prefetch(tensors,loop_count,shadow_label);
    assert(prefetch.instructions.nodes().size()==11);
    const auto& count=instruction(prefetch,0,"s_cmp_eq_u32");
    check_register(count.operands[0],codegen::s(41));
    assert(std::get<std::int64_t>(count.operands[1])==0);
    (void)instruction(prefetch,1,"s_setprio");
    (void)instruction(prefetch,2,"s_cbranch_scc1");
    assert(first_prefetch_loads(prefetch,0,shadow_label)==0);
    assert(first_prefetch_loads(prefetch,3,shadow_label)==8);

    constexpr std::array<std::array<unsigned,4>,2> staging_words{{{70,72,71,73},{74,76,75,77}}};
    for(unsigned tensor=0;tensor<2;++tensor) {
        for(unsigned access=0;access<4;++access) {
            const auto index=3+tensor*4+access;
            const auto& load=instruction(prefetch,index,access%2?"buffer_load_short_d16_hi":"buffer_load_short_d16");
            check_register(load.operands[0],codegen::v(staging_words[tensor][access]));
            check_register(load.operands[1],codegen::v(14+tensor));
            check_register(load.operands[2],codegen::s(52+4*tensor,4));
            if(access==0) assert(std::get<std::int64_t>(load.operands[3])==0);
            else check_register(load.operands[3],codegen::s(59+3*tensor+access));
            assert(prefetch.formats[index].instruction_modifier=="offen offset:0");
        }
    }

    std::vector<codegen::ReferenceAlias> aliases{{std::string(loop_count.alias),loop_count.reg}};
    for(const auto& tensor:tensors)
        for(const auto& binding:{tensor.staging,tensor.vector_offset,tensor.descriptor,tensor.scalar_offsets})
            aliases.push_back({std::string(binding.alias),binding.reg});
    std::ostringstream assembly;
    codegen::render_reference_program(assembly,prefetch,aliases);
    assert(assembly.str().find("s_cbranch_scc1 mock_shadow_start")!=std::string::npos);
    assert(assembly.str().find("buffer_load_short_d16_hi v[prefetch_stage_b+3], v[global_b+0], "
                               "s[descriptor_b:descriptor_b+3], s[scalar_b+2] offen offset:0")!=std::string::npos);
    auto invalid=tensors;
    invalid[1].descriptor.reg=codegen::s(57,4);
    check_rejected([&]{ (void)codegen::emit_first_prefetch(invalid,loop_count,shadow_label); });
}

void check_optimized_no_load_routes() {
    const codegen::OptimizedNoLoadInputs inputs{
        {codegen::s(80),"split"},{codegen::s(81),"alpha"},{codegen::s(82),"beta"},{codegen::s(83),"k"},
        {{{codegen::s(84),"m"},{codegen::s(85),"n"}}},
        {{{codegen::s(86),"wg_m"},{codegen::s(87),"wg_n"}}},
        {{{codegen::s(88),"groups_m"},{codegen::s(89),"groups_n"}}},
        codegen::s(90),codegen::s(91),codegen::s(92)};
    codegen::ReferenceProgram guards;
    codegen::emit_optimized_no_load_guards(guards,inputs,"ordinary","multiple_split");
    assert(guards.instructions.nodes().size()==22);
    const auto& split=instruction(guards,0,"s_and_b32");
    check_register(split.operands[1],codegen::s(80));
    assert(std::get<std::int64_t>(split.operands[2])==0xfff);
    assert(std::get<std::string>(
        instruction(guards,2,"s_cbranch_scc0").operands[0])=="multiple_split");
    for(const auto branch:{4u,6u,21u})
        assert(std::get<std::string>(instruction(guards,branch,"s_cbranch_scc0").operands[0])=="ordinary");
    for(const auto branch:{12u,18u})
        assert(std::get<std::string>(instruction(guards,branch,"s_cbranch_scc1").operands[0])=="ordinary");
    check_register(instruction(guards,19,"s_and_b32").operands[2],codegen::s(83));
}
}

int main() {
    check_tail_schedule();
    check_tail_values();
    check_remapped_schedule();
    check_first_prefetch();
    check_optimized_no_load_routes();
}
