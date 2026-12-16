// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/CodeGen/LiveVariables.h"
#include "llvm/CodeGen/MIRParser/MIRParser.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineModuleInfo.h"
#include "llvm/CodeGen/TargetRegisterInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/SHA256.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"

#include <cstdint>
#include <vector>

namespace {

struct reg_index {
    const llvm::TargetRegisterClass* reg_class;
    unsigned subreg;
};

void dump_aliases(const llvm::TargetRegisterInfo &registers) {
    llvm::SHA256 digest;
    unsigned aliases = 0;
    for (unsigned reg = 1; reg < registers.getNumRegs(); ++reg) {
        for (llvm::MCRegAliasIterator it(reg, &registers, true); it.isValid(); ++it) {
            const std::uint16_t alias = static_cast<std::uint16_t>((*it).id());
            const std::uint8_t bytes[] = {static_cast<std::uint8_t>(alias),
                                          static_cast<std::uint8_t>(alias >> 8)};
            digest.update(bytes);
            ++aliases;
        }
        const std::uint8_t separator[] = {0, 0};
        digest.update(separator);
    }
    llvm::outs() << "aliases " << registers.getNumRegs() - 1 << ' ' << aliases << ' '
                 << llvm::toHex(digest.final()) << '\n';
}

void check_superclasses(const llvm::TargetRegisterInfo &registers) {
    std::vector<reg_index> indices;
    for (unsigned id = 0; id < registers.getNumRegClasses(); ++id) {
        const auto *reg_class = registers.getRegClass(id);
        if (!reg_class->getNumRegs())
            continue;
        for (unsigned index = 1; index < registers.getNumSubRegIndices(); ++index) {
            if (registers.getSubReg(reg_class->getRegister(0), index))
                indices.push_back({reg_class, index});
        }
    }
    unsigned successes = 0;
    std::uint32_t state = 0xfe833273;
    auto next = [&] {
        state = state * 1664525u + 1013904223u;
        return state % indices.size();
    };
    llvm::SHA256 digest;
    for (unsigned i = 0; i < 18000; ++i) {
        const auto& a = indices[next()];
        const auto& b = indices[next()];
        unsigned pre_a = 0xffff, pre_b = 0xffff;
        const auto *result = registers.getCommonSuperRegClass(
            a.reg_class, a.subreg, b.reg_class, b.subreg, pre_a, pre_b);
        const std::uint16_t id = result ? result->getID() : 0xffff;
        successes += result != nullptr;
        const std::uint8_t bytes[] = {static_cast<std::uint8_t>(id),
            static_cast<std::uint8_t>(id >> 8),
            static_cast<std::uint8_t>(pre_a), static_cast<std::uint8_t>(pre_a >> 8),
            static_cast<std::uint8_t>(pre_b), static_cast<std::uint8_t>(pre_b >> 8)};
        digest.update(bytes);
    }
    llvm::outs() << "superclasses " << indices.size() << ' ' << successes << ' '
                 << llvm::toHex(digest.final()) << '\n';
}

}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4)
        return 2;
    llvm::InitializeAllTargetInfos();
    llvm::InitializeAllTargets();
    llvm::InitializeAllTargetMCs();
    llvm::InitializeAllAsmParsers();
    llvm::LLVMContext context;
    llvm::SMDiagnostic diagnostic;
    auto parser = llvm::createMIRParserFromFile(argv[1], diagnostic, context);
    if (!parser) {
        diagnostic.print(argv[0], llvm::errs());
        return 1;
    }
    auto module = parser->parseIRModule();
    if (!module)
        return 1;
    std::string error;
    const auto triple = module->getTargetTriple();
    const auto *target = llvm::TargetRegistry::lookupTarget(triple, error);
    if (!target) {
        llvm::errs() << error << '\n';
        return 1;
    }
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, argv[2], "", llvm::TargetOptions{}, std::nullopt, std::nullopt,
        llvm::CodeGenOptLevel::Default));
    llvm::MachineModuleInfo machine_module(machine.get());
    if (parser->parseMachineFunctions(*module, machine_module))
        return 1;
    for (auto &f : *module) {
        if (auto *mf = machine_module.getMachineFunction(f)) {
            if (argc == 4) {
                const auto *registers = mf->getSubtarget().getRegisterInfo();
                dump_aliases(*registers);
                check_superclasses(*registers);
                return 0;
            }
            if (!mf->verify(nullptr, "before live variables", &llvm::errs(), false))
                return 1;
            llvm::LiveVariables variables(*mf);
            if (!mf->verify(nullptr, "after live variables", &llvm::errs(), false))
                return 1;
            mf->print(llvm::outs());
            variables.print(llvm::outs());
        }
    }
}
