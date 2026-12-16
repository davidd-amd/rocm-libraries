// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/Pass.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>

#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>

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

unsigned insert_planned_waits(llvm::MachineFunction& function, const char* path) {
    auto buffer = llvm::MemoryBuffer::getFile(path);
    if (!buffer)
        llvm::report_fatal_error("Cannot read the K0 wait plan");
    auto parsed = llvm::json::parse((*buffer)->getBuffer());
    if (!parsed) {
        llvm::consumeError(parsed.takeError());
        llvm::report_fatal_error("Invalid K0 wait plan JSON");
    }
    const auto* plan = parsed->getAsObject();
    const auto* before = plan ? plan->getArray("before") : nullptr;
    const auto* waits = plan ? plan->getArray("waits") : nullptr;
    if (!before || !waits || waits->empty() || *before != snapshot(function))
        llvm::report_fatal_error("K0 wait plan does not match this machine function");

    const auto& tii = *function.getSubtarget().getInstrInfo();
    unsigned wait_opcode = 0;
    while (wait_opcode < tii.getNumOpcodes() && tii.getName(wait_opcode) != "S_WAITCNT")
        ++wait_opcode;
    if (wait_opcode == tii.getNumOpcodes())
        llvm::report_fatal_error("Cannot find the gfx90a wait opcode");

    std::map<std::pair<int, unsigned>, unsigned> remaining;
    for (const auto& value : *waits) {
        const auto* row = value.getAsArray();
        const auto block = row && row->size() == 3 ? (*row)[0].getAsInteger() : std::nullopt;
        const auto ordinal = row && row->size() == 3 ? (*row)[1].getAsInteger() : std::nullopt;
        const auto keep = row && row->size() == 3 ? (*row)[2].getAsInteger() : std::nullopt;
        if (!block || !ordinal || !keep || *block < 0 || *block > std::numeric_limits<int>::max()
            || *ordinal < 0 || *ordinal > std::numeric_limits<unsigned>::max()
            || *keep < 0 || *keep >= 63 || !remaining.emplace(std::pair{int(*block), unsigned(*ordinal)},
                                                               unsigned(*keep)).second)
            llvm::report_fatal_error("Invalid or duplicate K0 wait site");
    }

    for (auto& block : function) {
        if (!block.getName().ends_with(".wide") && !block.getName().ends_with(".wide.odd"))
            continue;
        unsigned ordinal = 0;
        for (auto& instruction : block) {
            const auto name = tii.getName(instruction.getOpcode());
            if (instruction.isMetaInstruction() || name == "S_WAITCNT" || name == "S_WAITCNT_soft"
                || name == "S_WAITCNT_lds_direct")
                continue;
            const auto decision = remaining.find({block.getNumber(), ordinal++});
            if (decision == remaining.end())
                continue;
            // gfx90a vmcnt uses bits [15:14] and [3:0]. Leave expcnt and lgkmcnt at their maxima.
            const auto keep = decision->second;
            const unsigned packed = 0x0F70 | (keep & 15) | ((keep & 48) << 10);
            llvm::BuildMI(block, instruction, instruction.getDebugLoc(), tii.get(wait_opcode)).addImm(packed);
            remaining.erase(decision);
        }
    }
    if (!remaining.empty())
        llvm::report_fatal_error("Unmatched K0 wait plan site");
    return waits->size();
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
        const char* plan_path = std::getenv("TL_K0_WAIT_PLAN");
        unsigned inserted = 0;
        if (plan_path) {
            if (function.getSubtarget().getCPU() != "gfx90a" || audit_path)
                llvm::report_fatal_error("K0 wait plans require gfx90a emission without trace capture");
            inserted = insert_planned_waits(function, plan_path);
            llvm::errs() << "StinkyTofu planned waits inserted=" << inserted << '\n';
        }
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
        return changed || inserted != 0;
    }
};
}

extern "C" llvm::FunctionPass* replace_wait_pass()
    asm("__wrap__ZN4llvm26createSIInsertWaitcntsPassEv");

extern "C" llvm::FunctionPass* replace_wait_pass() {
    return new wait_pass_through(original_wait_pass());
}
