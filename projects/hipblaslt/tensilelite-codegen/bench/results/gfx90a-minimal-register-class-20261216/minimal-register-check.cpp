// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/CodeGen/ValueTypes.h"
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
#include <array>
#include <time.h>

namespace {

double cpu_ms() {
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return now.tv_sec * 1000.0 + now.tv_nsec * 1e-6;
}

void check_classes(const llvm::TargetRegisterInfo& registers, bool measure) {
    constexpr std::array types{llvm::MVT::Other, llvm::MVT::i16, llvm::MVT::i32,
        llvm::MVT::i64, llvm::MVT::f16, llvm::MVT::f32, llvm::MVT::f64,
        llvm::MVT::v2f16, llvm::MVT::v2i32};
    std::vector<unsigned> numbers;
    const auto count = std::min(256u, registers.getNumRegs() - 1);
    for (unsigned i = 0; i < count; ++i)
        numbers.push_back(1 + i * (registers.getNumRegs() - 2) / (count - 1));

    llvm::SHA256 digest;
    unsigned total = 0, resolved = 0;
    for (const auto number : numbers) {
        for (auto type : types) {
            const auto* result = registers.getMinimalPhysRegClass(number, llvm::MVT(type));
            const unsigned id = result ? result->getID() : 65535u;
            const std::uint8_t bytes[] = {static_cast<std::uint8_t>(id),
                                          static_cast<std::uint8_t>(id >> 8)};
            digest.update(bytes);
            ++total;
            resolved += result != nullptr;
        }
    }
    llvm::outs() << "minimal classes " << total << ' ' << resolved << ' '
                 << llvm::toHex(digest.final()) << '\n';
    if (measure) {
        constexpr int repeats = 25;
        unsigned checksum = 0;
        const double start = cpu_ms();
        for (int i = 0; i < repeats; ++i) {
            for (const auto number : numbers) {
                for (auto type : types) {
                    const auto* result = registers.getMinimalPhysRegClass(number, llvm::MVT(type));
                    checksum += result ? result->getID() : 65535u;
                }
            }
        }
        llvm::outs() << "minimal class CPU " << (cpu_ms() - start) / repeats
                     << " ms checksum " << checksum << '\n';
    }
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
            check_classes(*mf->getSubtarget().getRegisterInfo(), argc == 4);
            return 0;
        }
    }
}
