// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/Pass.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/raw_ostream.h>

#include <memory>

// GNU --wrap redirects the pinned static AMDGPU backend's wait-pass factory.
extern "C" llvm::FunctionPass* original_wait_pass()
    asm("__real__ZN4llvm26createSIInsertWaitcntsPassEv");

namespace {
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
        const bool changed = stock->runOnFunction(function.getFunction());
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
