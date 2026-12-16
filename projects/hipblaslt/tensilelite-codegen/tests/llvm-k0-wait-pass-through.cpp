// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <llvm/ADT/BitVector.h>
#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/Pass.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <vector>

// GNU --wrap redirects the pinned static AMDGPU backend's wait-pass factory.
extern "C" llvm::FunctionPass* original_wait_pass()
    asm("__real__ZN4llvm26createSIInsertWaitcntsPassEv");

namespace {
llvm::MCRegister physical_register(const llvm::MachineOperand& operand,
                                   const llvm::TargetRegisterInfo& registers) {
    auto reg = operand.getReg().asMCReg();
    if (const auto subreg = operand.getSubReg())
        reg = registers.getSubReg(reg, subreg);
    if (!reg)
        llvm::report_fatal_error("Missing physical subregister in the K0 wait adapter");
    return reg;
}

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
                const auto reg = physical_register(operand, registers);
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

constexpr unsigned vmcnt_max = 63;

unsigned decode_vmcnt(unsigned packed) {
    return (packed & 15) | ((packed >> 10) & 48);
}

bool is_wide_block(const llvm::MachineBasicBlock& block) {
    return block.getName().ends_with(".wide") || block.getName().ends_with(".wide.odd");
}

struct wait_site {
    llvm::MachineInstr* anchor;
    unsigned ordinal;
    unsigned keep;
};

struct machine_op {
    llvm::MachineInstr* instruction;
    llvm::BitVector load_defs;
    llvm::BitVector touched;
    unsigned ordinal = 0;
    unsigned existing_wait = vmcnt_max;
};

// Port of StinkyTofu's PerPredQueue, mergeFromPredecessors and waitToDrain
// for in-order VMEM loads. LLVM owns the CFG and physical register units.
struct predecessor_queue {
    const llvm::MachineBasicBlock* predecessor = nullptr;
    std::vector<const machine_op*> loads;
    bool operator==(const predecessor_queue&) const = default;
};

using queues = std::vector<predecessor_queue>;

void drain(queues& pending, unsigned keep) {
    for (auto& queue : pending)
        if (queue.loads.size() > keep)
            queue.loads.erase(queue.loads.begin(), queue.loads.end() - keep);
}

queues transfer(const std::vector<machine_op>& body, queues pending, std::vector<wait_site>* plan = nullptr) {
    for (const auto& op : body) {
        if (op.existing_wait != vmcnt_max) {
            drain(pending, op.existing_wait);
            continue;
        }
        unsigned keep = vmcnt_max;
        for (const auto& queue : pending) {
            const auto producer = std::find_if(queue.loads.begin(), queue.loads.end(), [&](const auto* load) {
                return op.touched.anyCommon(load->load_defs);
            });
            if (producer != queue.loads.end())
                keep = std::min(keep, unsigned(queue.loads.end() - producer - 1));
        }
        if (keep != vmcnt_max) {
            drain(pending, keep);
            if (plan)
                plan->push_back({op.instruction, op.ordinal, keep});
        }
        if (op.load_defs.any()) {
            for (auto& queue : pending) {
                if (queue.loads.size() >= vmcnt_max)
                    llvm::report_fatal_error("VMEM queue saturation is outside the K0 wait adapter");
                queue.loads.push_back(&op);
            }
        }
    }
    return pending;
}

std::vector<wait_site> plan_wide_waits(llvm::MachineFunction& function) {
    const auto& tii = *function.getSubtarget().getInstrInfo();
    const auto& tri = *function.getSubtarget().getRegisterInfo();
    auto& entry = function.front();
    std::set<const llvm::MachineBasicBlock*> scope;
    std::vector<const llvm::MachineBasicBlock*> work;
    for (const auto& block : function)
        if (is_wide_block(block) && scope.insert(&block).second)
            work.push_back(&block);
    if (work.empty())
        llvm::report_fatal_error("The K0 wait adapter requires a wide staging path");
    for (size_t index = 0; index < work.size(); ++index)
        for (const auto* pred : work[index]->predecessors())
            if (scope.insert(pred).second)
                work.push_back(pred);
    if (!scope.contains(&entry))
        llvm::report_fatal_error("The K0 wide staging path is unreachable");

    std::map<const llvm::MachineBasicBlock*, std::vector<machine_op>> bodies;
    for (auto& block : function) {
        if (!scope.contains(&block))
            continue;
        auto& body = bodies[&block];
        unsigned ordinal = 0;
        for (auto& instruction : block) {
            const auto opcode = tii.getName(instruction.getOpcode());
            if (instruction.isMetaInstruction() || opcode == "S_WAITCNT_lds_direct")
                continue;
            if (opcode == "S_WAITCNT" || opcode == "S_WAITCNT_soft") {
                const auto keep = decode_vmcnt(instruction.getOperand(0).getImm());
                if (keep != vmcnt_max)
                    body.push_back({&instruction, {}, {}, 0, keep});
                continue;
            }
            const bool load = opcode.starts_with("GLOBAL_LOAD_") && !opcode.contains("LDS");
            if (!load && (opcode.starts_with("GLOBAL_") || opcode.starts_with("BUFFER_")
                       || opcode.starts_with("TBUFFER_") || opcode.starts_with("FLAT_")
                       || opcode.starts_with("IMAGE_") || opcode.starts_with("SCRATCH_")
                       || opcode.starts_with("DS_DIRECT") || opcode.starts_with("S_SENDMSG")))
                llvm::report_fatal_error(llvm::Twine("Unsupported async instruction in K0 wide path: ") + opcode);
            machine_op op{&instruction, llvm::BitVector(tri.getNumRegUnits()),
                          llvm::BitVector(tri.getNumRegUnits()), ordinal++};
            for (const auto& operand : instruction.operands()) {
                if (!operand.isReg() || !operand.getReg() || (operand.isUse() && operand.isUndef()))
                    continue;
                const auto reg = physical_register(operand, tri);
                for (const auto unit : tri.regunits(reg)) {
                    op.touched.set(static_cast<unsigned>(unit));
                    if (load && operand.isDef())
                        op.load_defs.set(static_cast<unsigned>(unit));
                }
            }
            if (load && op.load_defs.none())
                llvm::report_fatal_error("Global load without a physical destination in the K0 wait adapter");
            body.push_back(std::move(op));
        }
    }

    std::map<const llvm::MachineBasicBlock*, queues> exits;
    const auto incoming = [&](const llvm::MachineBasicBlock& block) {
        queues pending;
        if (&block == &entry)
            pending.emplace_back();
        for (const auto* pred : block.predecessors()) {
            const auto exit = exits.find(pred);
            if (exit == exits.end())
                continue;
            for (const auto& old : exit->second) {
                predecessor_queue seeded{pred, old.loads};
                if (std::find(pending.begin(), pending.end(), seeded) == pending.end())
                    pending.push_back(std::move(seeded));
            }
        }
        return pending;
    };

    for (unsigned iteration = 0; iteration < 256; ++iteration) {
        bool changed = false;
        for (const auto& block : function) {
            const auto body = bodies.find(&block);
            if (body == bodies.end())
                continue;
            auto pending = incoming(block);
            if (pending.empty())
                continue;
            auto outgoing = transfer(body->second, std::move(pending));
            auto [exit, fresh] = exits.try_emplace(&block);
            if (fresh || exit->second != outgoing) {
                exit->second = std::move(outgoing);
                changed = true;
            }
        }
        if (changed)
            continue;
        std::vector<wait_site> plan;
        for (const auto& block : function) {
            if (!is_wide_block(block))
                continue;
            if (!exits.contains(&block))
                llvm::report_fatal_error("The analysis did not visit a K0 wide block");
            transfer(bodies.at(&block), incoming(block), &plan);
        }
        return plan;
    }
    llvm::report_fatal_error("K0 wait queues failed to converge");
}

llvm::json::Array insert_wide_waits(llvm::MachineFunction& function, const std::vector<wait_site>& plan) {
    const auto& tii = *function.getSubtarget().getInstrInfo();
    unsigned opcode = 0;
    while (opcode < tii.getNumOpcodes() && tii.getName(opcode) != "S_WAITCNT")
        ++opcode;
    if (opcode == tii.getNumOpcodes())
        llvm::report_fatal_error("Cannot find the gfx90a wait opcode");

    llvm::json::Array audit;
    for (const auto& site : plan) {
        auto& block = *site.anchor->getParent();
        // Leave expcnt and lgkmcnt at their maxima.
        const unsigned packed = 0x0F70 | (site.keep & 15) | ((site.keep & 48) << 10);
        llvm::BuildMI(block, *site.anchor, site.anchor->getDebugLoc(), tii.get(opcode)).addImm(packed);
        audit.push_back(llvm::json::Array{block.getNumber(), site.ordinal, site.keep});
    }
    return audit;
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
        llvm::json::Array inserted;
        if (std::getenv("TL_K0_STINKY_WAITS")) {
            if (function.getSubtarget().getCPU() != "gfx90a")
                llvm::report_fatal_error("K0 wait insertion requires gfx90a");
            auto plan = plan_wide_waits(function);
            if (plan.empty())
                llvm::report_fatal_error("The K0 wide path has no VMEM waits to insert");
            if (std::getenv("TL_K0_STINKY_TIGHTEN")) {
                const auto site = std::find_if(plan.begin(), plan.end(), [](const auto& wait) { return wait.keep > 0; });
                if (site == plan.end())
                    llvm::report_fatal_error("No partial K0 wait to tighten");
                site->keep = 0;
            }
            inserted = insert_wide_waits(function, plan);
            llvm::errs() << "StinkyTofu planned waits inserted=" << inserted.size() << '\n';
        }
        const bool inserted_waits = !inserted.empty();
        const bool changed = stock->runOnFunction(function.getFunction());
        if (audit) {
            std::error_code error;
            llvm::raw_fd_ostream report(audit_path, error);
            if (error)
                llvm::report_fatal_error("Cannot write the K0 wait audit");
            report << llvm::json::Value(llvm::json::Object{{"before", std::move(before)},
                                                        {"after", snapshot(function)}, {"inserted", std::move(inserted)}}) << '\n';
            report.close();
            if (report.has_error())
                llvm::report_fatal_error("Cannot finish the K0 wait audit");
        }
        llvm::errs() << "wait pass-through " << function.getSubtarget().getCPU() << ' '
                     << function.getName() << " changed=" << changed << '\n';
        return changed || inserted_waits;
    }
};
}

extern "C" llvm::FunctionPass* replace_wait_pass()
    asm("__wrap__ZN4llvm26createSIInsertWaitcntsPassEv");

extern "C" llvm::FunctionPass* replace_wait_pass() {
    return new wait_pass_through(original_wait_pass());
}
