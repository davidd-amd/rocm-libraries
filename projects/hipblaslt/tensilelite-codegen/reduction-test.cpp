// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reduction.hpp"
#include "reduction-indices-test.hpp"

#include <cassert>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

std::vector<const c::Instruction*> instructions(const c::KernelAssembly& assembly) {
    std::vector<const c::Instruction*> result;
    for (const auto& section:assembly.sections)
        if (const auto* instructions=std::get_if<c::ReferenceInstructions>(&section))
            for (const auto& node:instructions->sequence.nodes())
                if (const auto* instruction=std::get_if<c::Instruction>(&node))
                    result.push_back(instruction);
    return result;
}

unsigned first_prefetch_loads(const c::KernelAssembly& assembly,unsigned full_steps) {
    bool zero=false;
    unsigned loads=0;
    for (const auto* instruction:instructions(assembly)) {
        const auto& op=instruction->opcode;
        const auto& args=instruction->operands;
        if (op=="s_cmp_eq_u32") {
            const auto counter=std::get<c::Reg>(args.at(0));
            assert(counter.bank==c::Bank::Scalar && counter.first==12);
            zero=full_steps==std::get<std::int64_t>(args.at(1));
        } else if (op=="s_cbranch_scc1") {
            assert(std::get<std::string>(args.at(0))=="label_ShadowInitStart");
            if (zero) return loads;
        } else if (op=="buffer_load_short_d16" || op=="buffer_load_short_d16_hi") {
            const auto dst=std::get<c::Reg>(args.at(0));
            constexpr std::array order{18u,20u,19u,21u,22u,24u,23u,25u};
            assert(dst.bank==c::Bank::Vector && dst.first==order.at(loads));
            assert((loads%2==1)==(op=="buffer_load_short_d16_hi"));
            ++loads;
        } else {
            assert(op=="s_setprio");
        }
    }
    return loads;
}

void check_tail(const c::KernelAssembly& guard,const c::KernelAssembly& tail) {
    const auto prefix=instructions(guard);
    assert(prefix.size()==3 && prefix[0]->opcode=="s_cmp_eq_u32");
    assert(std::get<c::Reg>(prefix[0]->operands.at(0)).first==12);
    assert(std::get<std::int64_t>(prefix[0]->operands.at(1))==0);
    assert(prefix[1]->opcode=="s_mov_b32" && std::get<c::Reg>(prefix[1]->operands.at(0)).first==13);
    assert(std::get<std::int64_t>(prefix[1]->operands.at(1))==0);
    assert(prefix[2]->opcode=="s_cbranch_scc1");
    assert(std::get<std::string>(prefix[2]->operands.at(0))=="label_SkipTailLoopL");

    // One MFMA consumes a 16-wide K step. A split-local partial K of 9
    // takes this path just once and then exits with a negative remainder.
    const auto body=instructions(tail);
    const auto step=std::find_if(body.begin(),body.end(),[](const auto* insn) {
        return (insn->opcode=="s_sub_u32" || insn->opcode=="s_sub_i32") &&
            insn->operands.size()==3 &&
            std::get_if<c::Reg>(&insn->operands[0]) &&
            std::get<c::Reg>(insn->operands[0]).first==12;
    });
    assert(step!=body.end() && std::get<std::int64_t>((*step)->operands.at(2))==16);
    assert(std::any_of(body.begin(),step,[](const auto* insn) { return insn->opcode=="v_lshlrev_b64"; }));
    assert(std::any_of(body.begin(),step,[](const auto* insn) { return insn->opcode=="v_mfma_f32_16x16x16_f16"; }));
}

} // namespace

int main() {
    tensilelite::test::check_reduction_indices();
    tensilelite::test::check_asymmetric_reduction_indices();
    const auto entry=c::emit_kernel_entry(app::k0_entry_inputs,app::k0_entry_registers);
    const auto route=app::k0_ordinary_routed_arguments(entry.bindings,c::ArgumentForm::PointerArray);
    const auto batch=c::emit_batch_addresses(route,app::k0_batch_inputs(entry.bindings),
        app::resolve_k0_batch_registers());
    const auto reduction=app::emit_k0_reduction(entry.bindings,route,batch,app::allocate_k0_reduction_accumulators());
    assert(reduction.accumulators.first==0 && reduction.accumulators.width==4);
    assert(reduction.tiles_x.range.first==14 && reduction.tiles_y.range.first==15);
    assert(first_prefetch_loads(reduction.spans[2],0)==0);
    assert(first_prefetch_loads(reduction.spans[2],1)==8);
    check_tail(reduction.spans[8],reduction.spans[9]);

    // Deliberately use disjoint, noncanonical A and B operand registers.
    const c::ReductionOperandPairs operands{{"packed_a",c::v(22,2)},
        {"packed_b",c::v(34,2)},{"high_b",c::v(36,2)}};
    c::reduction_detail::Writer compute;
    c::reduction_detail::mfma(compute,operands,{4,4});
    const auto text=c::render_reference_assembly(compute.assembly);
    assert(text.starts_with("v_mfma_f32_16x16x16_f16 acc[4:7], "
        "v[packed_b+0+0+0:packed_b+0+0+0+1], v[packed_a+0+0+0:packed_a+0+0+0+1], acc[4:7]"));
}
