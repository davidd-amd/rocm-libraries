// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm/CodeGen/LiveInterval.h"
#include "llvm/CodeGen/MIRParser/MIRParser.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineModuleInfo.h"
#include "llvm/CodeGen/SlotIndexes.h"
#include "llvm/CodeGen/TargetInstrInfo.h"
#include "llvm/CodeGen/TargetOpcodes.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"

#include <array>
#include <cstdlib>
#include <random>
#include <vector>

namespace llvm {
VNInfo *extendOrAddBlockPrefix(LiveRange &, SlotIndex, SlotIndex, VNInfo *);
}

namespace {

void compare_ranges(llvm::MachineFunction &function) {
    auto &block = function.front();
    const auto &instruction_info = *function.getSubtarget().getInstrInfo();
    for (unsigned i = 0; i < 128; ++i)
        llvm::BuildMI(block, block.begin(), llvm::DebugLoc(),
                      instruction_info.get(llvm::TargetOpcode::IMPLICIT_DEF));

    llvm::SlotIndexes indexes(function);
    std::vector<llvm::SlotIndex> slots;
    slots.reserve(384);
    auto slot = indexes.getMBBStartIdx(&block);
    for (unsigned i = 0; i < 384; ++i) {
        slots.push_back(slot);
        slot = slot.getNextSlot();
    }

    std::mt19937 rng(20261216);
    for (bool set_backed : {false, true}) {
        unsigned extensions = 0;
        unsigned insertions = 0;
        unsigned same_boundary = 0;
        for (unsigned trial = 0; trial < 25000; ++trial) {
            llvm::LiveRange expected(set_backed), actual(set_backed);
            std::array<llvm::VNInfo, 4> values{{
                {0, slots[1]}, {1, slots[2]}, {2, slots[3]}, {3, slots[4]},
            }};
            const unsigned n = trial % 31;
            for (unsigned segment = 0, start = rng() % 12; segment < n; ++segment) {
                const unsigned end = start + 1 + rng() % 5;
                llvm::LiveRange::Segment interval(
                    slots[start], slots[end], &values[rng() % values.size()]);
                expected.addSegment(interval);
                actual.addSegment(interval);
                start = end + 1 + rng() % 5;
            }
            const unsigned start = rng() % 380;
            const unsigned use = start + 1 + rng() % (383 - start);
            auto *extended = expected.extendInBlock(slots[start], slots[use]);
            auto *value = extended ? extended : &values[rng() % values.size()];
            if (!extended) {
                ++insertions;
                expected.addSegment({slots[start], slots[use], value});
            } else {
                ++extensions;
            }
            auto *inserted = llvm::extendOrAddBlockPrefix(actual, slots[start], slots[use], value);
            if (inserted != extended)
                std::abort();
            if (set_backed) {
                expected.flushSegmentSet();
                actual.flushSegmentSet();
            }
            if (actual.segments.size() != expected.segments.size())
                std::abort();
            for (unsigned i = 0; i < actual.segments.size(); ++i) {
                const auto &a = actual.segments[i];
                const auto &e = expected.segments[i];
                if (a.start != e.start || a.end != e.end || a.valno != e.valno)
                    std::abort();
                if (a.start == slots[start] || a.end == slots[use])
                    ++same_boundary;
            }
        }
        llvm::outs() << (set_backed ? "set" : "vector") << '\t' << extensions
                     << '\t' << insertions << '\t' << same_boundary << '\n';
    }
}

}

int main(int argc, char **argv) {
    if (argc != 3)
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
    const auto triple = module->getTargetTriple();
    std::string error;
    const auto *target = llvm::TargetRegistry::lookupTarget(triple, error);
    if (!target) {
        llvm::errs() << error << '\n';
        return 1;
    }
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, argv[2], "", llvm::TargetOptions{}, std::nullopt, std::nullopt,
        llvm::CodeGenOptLevel::Default));
    if (!machine)
        return 1;
    llvm::MachineModuleInfo machine_module(machine.get());
    if (parser->parseMachineFunctions(*module, machine_module))
        return 1;
    for (auto &ir_function : *module) {
        if (auto *function = machine_module.getMachineFunction(ir_function)) {
            if (!function->empty()) {
                compare_ranges(*function);
                return 0;
            }
        }
    }
    return 1;
}
