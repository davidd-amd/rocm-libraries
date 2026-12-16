// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/Pass.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/raw_ostream.h>

#include <cstdlib>
#include <memory>

// GNU --wrap redirects the pinned static AMDGPU backend's wait-pass factory.
extern "C" llvm::FunctionPass* original_wait_pass()
    asm("__real__ZN4llvm26createSIInsertWaitcntsPassEv");

namespace {
llvm::json::Array snapshot(const llvm::MachineFunction& function) {
    const auto& subtarget = function.getSubtarget();
    const auto& instructions = *subtarget.getInstrInfo();
    const auto& registers = *subtarget.getRegisterInfo();
    llvm::json::Array blocks;
    for (const auto& block : function) {
        llvm::json::Array successors, body;
        for (const auto* successor : block.successors())
            successors.push_back(successor->getNumber());
        for (const auto& instruction : block) {
            if (instruction.isMetaInstruction())
                continue;
            const auto opcode = instructions.getName(instruction.getOpcode());
            llvm::json::Array defs, uses;
            for (const auto& operand : instruction.operands()) {
                if (!operand.isReg() || !operand.getReg() || (operand.isUse() && operand.isUndef()))
                    continue;
                auto reg = operand.getReg().asMCReg();
                if (const auto subreg = operand.getSubReg())
                    reg = registers.getSubReg(reg, subreg);
                if (!reg)
                    llvm::report_fatal_error("Missing physical subregister in the K0 wait audit");
                auto& units = operand.isDef() ? defs : uses;
                for (const auto unit : registers.regunits(reg))
                    units.push_back(static_cast<unsigned>(unit));
            }
            llvm::json::Object record{{"op", opcode}, {"defs", std::move(defs)}, {"uses", std::move(uses)}};
            if (opcode == "S_WAITCNT" || opcode == "S_WAITCNT_soft")
                record["packed_wait"] = instruction.getOperand(0).getImm();
            body.push_back(std::move(record));
        }
        blocks.push_back(llvm::json::Object{{"id", block.getNumber()}, {"name", block.getName()},
                                          {"successors", std::move(successors)}, {"body", std::move(body)}});
    }
    return blocks;
}

class wait_pass_through final : public llvm::MachineFunctionPass {
    std::unique_ptr<llvm::FunctionPass> stock;

public:
    explicit wait_pass_through(llvm::FunctionPass* pass)
        : MachineFunctionPass(*const_cast<char*>(static_cast<const char*>(pass->getPassID()))),
          stock(pass) {}

    llvm::StringRef getPassName() const override { return "TensileLite wait pass-through"; }

    bool doInitialization(llvm::Module& module) override {
        // Each legacy pass owns its resolver. Both query the same pass manager.
        stock->setResolver(new llvm::AnalysisResolver(getResolver()->getPMDataManager()));
        const bool wrapper_changed = MachineFunctionPass::doInitialization(module);
        const bool stock_changed = stock->doInitialization(module);
        return wrapper_changed || stock_changed;
    }
    bool doFinalization(llvm::Module& module) override { return stock->doFinalization(module); }
    void releaseMemory() override { stock->releaseMemory(); }

private:
    void getAnalysisUsage(llvm::AnalysisUsage& usage) const override {
        stock->getAnalysisUsage(usage);
    }

    bool runOnMachineFunction(llvm::MachineFunction& function) override {
        if (!function.getProperties().hasNoVRegs())
            llvm::report_fatal_error("Wait pass encountered virtual registers");
        auto& resolver = *stock->getResolver();
        resolver.clearAnalysisImpls();
        llvm::AnalysisUsage usage;
        stock->getAnalysisUsage(usage);
        for (const auto id : usage.getRequiredSet()) {
            auto* analysis = getResolver()->findImplPass(id);
            if (!analysis)
                llvm::report_fatal_error("Missing required analysis in the wait adapter");
            resolver.addAnalysisImplsPair(id, analysis);
        }
        const char* audit_path = std::getenv("TL_K0_WAIT_AUDIT");
        const bool audit = audit_path && function.getSubtarget().getCPU() == "gfx90a";
        llvm::json::Array before;
        if (audit)
            before = snapshot(function);
        const bool changed = stock->runOnFunction(function.getFunction());
        if (audit) {
            std::error_code error;
            llvm::raw_fd_ostream report(audit_path, error);
            if (error)
                llvm::report_fatal_error("Cannot write the K0 wait audit");
            report << llvm::json::Value(llvm::json::Object{{"before", std::move(before)},
                                                        {"after", snapshot(function)}}) << '\n';
            report.close();
            if (report.has_error())
                llvm::report_fatal_error("Cannot finish the K0 wait audit");
        }
        llvm::errs() << "wait pass-through " << function.getSubtarget().getCPU() << ' '
                     << function.getName() << " changed=" << changed << '\n';
        return changed;
    }
};
}

extern "C" llvm::FunctionPass* replace_wait_pass()
    asm("__wrap__ZN4llvm26createSIInsertWaitcntsPassEv");

extern "C" llvm::FunctionPass* replace_wait_pass() {
    return new wait_pass_through(original_wait_pass());
}
