// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-divider-schedule.hpp"
#include "llvm-split-count.hpp"

#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/IR/BasicBlock.h>

#include <array>
#include <iterator>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace tensilelite::codegen {
namespace {

constexpr llvm::StringLiteral begin_marker = ";; tensilelite reciprocal begin";
constexpr llvm::StringLiteral end_marker = ";; tensilelite reciprocal end";

using operand = std::variant<llvm::Register, int64_t>;

struct instruction_form {
    llvm::StringRef opcode;
    std::vector<operand> operands;
};

struct schedule_slot {
    instruction_form pinned;
    instruction_form equivalent{};
};

bool matches(const llvm::MachineInstr& mi, llvm::StringRef name, const instruction_form& form) {
    if (name != form.opcode || mi.getNumExplicitOperands() != form.operands.size()) return false;
    for (unsigned i = 0; i < form.operands.size(); ++i) {
        const auto& value = mi.getOperand(i);
        const auto& want = form.operands[i];
        if (const auto* reg = std::get_if<llvm::Register>(&want)) {
            if (!value.isReg() || value.getReg() != *reg) return false;
        } else if (!value.isImm() || value.getImm() != std::get<int64_t>(want)) {
            return false;
        }
    }
    return true;
}

llvm::StringRef asm_text(const llvm::MachineInstr& mi) {
    if (!mi.isInlineAsm() || !mi.getOperand(0).isSymbol()) return {};
    return mi.getOperand(0).getSymbolName();
}

class divider_schedule_pass : public llvm::MachineFunctionPass {
public:
    static char ID;
    explicit divider_schedule_pass(const llvm_split_count_input& input)
        : MachineFunctionPass(ID), input_(input) {}

    llvm::StringRef getPassName() const override { return "TensileLite gfx950 reciprocal schedule"; }

    bool runOnMachineFunction(llvm::MachineFunction& function) override {
        const auto& info = *function.getSubtarget().getInstrInfo();
        const auto& registers = *function.getSubtarget().getRegisterInfo();
        const auto physical_register = [&](const std::string& name) -> llvm::Register {
            for (unsigned i = 1; i < registers.getNumRegs(); ++i) {
                if (llvm::StringRef(registers.getName(llvm::MCRegister(i))) == name)
                    return llvm::Register(i);
            }
            throw std::runtime_error("missing expected AMDGPU register: " + name);
        };
        const auto scalar = [&](unsigned n) { return physical_register("SGPR" + std::to_string(n)); };
        const auto vector = [&](unsigned n) { return physical_register("VGPR" + std::to_string(n)); };

        const auto q = vector(input_.vector_quotient);
        const auto r = vector(input_.vector_remainder);
        const auto n = scalar(input_.loop_count);
        const auto d = scalar(input_.remainder);
        const auto gsu = scalar(input_.packed_gsu);
        const auto exec = physical_register("EXEC");
        constexpr int64_t zero = 0, one = 1, minus_one = -1;
        const auto product = schedule_slot{
            {"V_MUL_U32_U24_e64", {r, q, d, zero}},
            {"V_MUL_U32_U24_e32", {r, d, q}}};
        const auto difference = schedule_slot{{"V_SUB_U32_e32", {r, n, r}}};
        const auto reset = schedule_slot{{"S_MOV_B64", {exec, minus_one}}};
        const std::array schedule{
            schedule_slot{{"S_AND_B32", {d, gsu, int64_t(input_.mask)}}},
            schedule_slot{{"V_CVT_F32_U32_e32", {q, d}}},
            schedule_slot{{"V_RCP_IFLAG_F32_e32", {q, q}}, {"V_RCP_F32_e32", {q, q}}},
            schedule_slot{{"V_CVT_F32_U32_e32", {r, n}}},
            schedule_slot{{"V_MUL_F32_e32", {q, q, r}}},
            schedule_slot{{"V_CVT_U32_F32_e32", {q, q}}},
            product,
            difference,
            schedule_slot{{"V_CMPX_EQ_U32_e64", {exec, r, d}}, {"V_CMP_EQ_U32_e64", {exec, d, r}}},
            schedule_slot{{"V_ADD_U32_e32", {q, one, q}}},
            schedule_slot{{"V_MOV_B32_e32", {r, zero}}},
            reset,
            schedule_slot{{"V_CMPX_GT_U32_e64", {exec, r, d}}, {"V_CMP_LT_U32_e64", {exec, d, r}}},
            schedule_slot{{"V_SUB_U32_e64", {q, q, one, zero}},
                          {"V_ADD_U32_e32", {q, minus_one, q}}},
            product,
            difference,
            reset,
            schedule_slot{{"V_READFIRSTLANE_B32", {n, q}}},
            schedule_slot{{"V_READFIRSTLANE_B32", {d, r}}},
        };

        std::vector<llvm::MachineInstr*> padding;
        std::vector<std::pair<llvm::MachineInstr*, const instruction_form*>> replacements;
        std::size_t index = 0;
        bool inside = false;
        bool found = false;
        for (auto& block : function) {
            for (auto& mi : block) {
                const auto machine_asm = asm_text(mi);
                if (machine_asm == begin_marker) {
                    if (inside || found || !block.getBasicBlock() || block.getBasicBlock()->getName() != "split")
                        throw std::runtime_error("unexpected LLVM reciprocal divider beginning");
                    inside = true;
                    continue;
                }
                if (machine_asm == end_marker) {
                    if (!inside || index != schedule.size())
                        throw std::runtime_error("incomplete LLVM reciprocal divider schedule at instruction " +
                                                 std::to_string(index));
                    inside = false;
                    found = true;
                    continue;
                }
                if (!inside || mi.isDebugInstr() || (mi.isInlineAsm() && machine_asm.empty())) continue;
                const auto name = info.getName(mi.getOpcode());
                if (name == "S_NOP" && mi.getNumExplicitOperands() == 1 &&
                    mi.getOperand(0).isImm() && mi.getOperand(0).getImm() == 0) {
                    const auto next = std::next(mi.getIterator());
                    if ((mi.getIterator() != block.instr_begin() && std::prev(mi.getIterator())->isInlineAsm()) ||
                        (next != block.instr_end() && next->isInlineAsm())) {
                        padding.push_back(&mi);
                        continue;
                    }
                }
                if (index >= schedule.size())
                    throw std::runtime_error("extra instruction in LLVM reciprocal divider: " + name.str());
                const auto& slot = schedule[index++];
                if (matches(mi, name, slot.pinned)) continue;
                if (matches(mi, name, slot.equivalent)) {
                    replacements.emplace_back(&mi, &slot.pinned);
                    continue;
                }
                throw std::runtime_error("unexpected LLVM reciprocal divider operation " + name.str() +
                                         " at instruction " + std::to_string(index) +
                                         ", expected " + slot.pinned.opcode.str());
            }
            if (inside) throw std::runtime_error("LLVM reciprocal divider crossed a machine basic block");
        }
        if (!found) throw std::runtime_error("LLVM reciprocal divider markers are missing");

        // Only discard constraint padding after checking every instruction and operand
        // against the pinned gfx950 schedule, including the two exact EXEC restores.
        for (auto* nop : padding) nop->eraseFromParent();
        for (const auto& [mi, form] : replacements) {
            unsigned opcode = 0;
            for (; opcode < info.getNumOpcodes(); ++opcode) {
                if (info.getName(opcode) == form->opcode) break;
            }
            if (opcode == info.getNumOpcodes())
                throw std::runtime_error("missing expected AMDGPU instruction: " + form->opcode.str());
            const auto& descriptor = info.get(opcode);
            if (descriptor.getNumOperands() != form->operands.size())
                throw std::runtime_error("unexpected AMDGPU instruction operands for " + form->opcode.str());
            auto replacement = llvm::BuildMI(*mi->getParent(), *mi, mi->getDebugLoc(), descriptor);
            for (unsigned i = 0; i < form->operands.size(); ++i) {
                const auto& value = form->operands[i];
                if (const auto* reg = std::get_if<llvm::Register>(&value))
                    replacement.addReg(*reg, i < descriptor.getNumDefs() ? llvm::RegState::Define : 0);
                else
                    replacement.addImm(std::get<int64_t>(value));
            }
            mi->eraseFromParent();
        }
        return !padding.empty() || !replacements.empty();
    }

private:
    const llvm_split_count_input& input_;
};
char divider_schedule_pass::ID;

}

llvm::MachineFunctionPass* preserve_llvm_divider_schedule(const llvm_split_count_input& input) {
    return new divider_schedule_pass(input);
}

}
