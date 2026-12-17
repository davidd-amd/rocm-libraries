// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "../app/k0-symbol.hpp"
#include "../app/k1-symbol.hpp"

#include <llvm/ADT/BitVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringSwitch.h>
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
#include <optional>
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
        llvm::report_fatal_error("Missing physical subregister in the gfx90a wait adapter");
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

enum class counter { vmem, lgkm };
constexpr unsigned vmcnt_max = 63;
constexpr unsigned lgkmcnt_max = 15;

unsigned max_keep(counter kind) {
    return kind == counter::vmem ? vmcnt_max : lgkmcnt_max;
}

unsigned decode_vmcnt(unsigned packed) {
    return (packed & 15) | ((packed >> 10) & 48);
}

void check_native_instructions(const llvm::MachineFunction& function) {
    const auto& tii = *function.getSubtarget().getInstrInfo();
    for (const auto& block : function) {
        for (const auto& instruction : block.instrs()) {
            const auto opcode = tii.getName(instruction.getOpcode());
            if (instruction.isBundle() || instruction.isBundled())
                llvm::report_fatal_error(llvm::Twine("Unsupported native wait bundle: ") + opcode);
            if (opcode == "S_WAITCNT_soft") {
                const auto packed = static_cast<unsigned>(instruction.getOperand(0).getImm());
                const auto vmem = decode_vmcnt(packed);
                const auto lgkm = (packed >> 8) & lgkmcnt_max;
                if ((vmem != 0 && vmem != vmcnt_max) || (lgkm != 0 && lgkm != lgkmcnt_max)
                    || ((packed >> 4) & 7) != 7)
                    llvm::report_fatal_error("Unsupported native soft wait counters");
                continue;
            }
            if (instruction.isMetaInstruction())
                continue;
            // Admit only the asynchronous operations modeled for K0/K1. Use
            // LLVM's memory and side-effect flags to catch unfamiliar families.
            const bool supported = llvm::StringSwitch<bool>(opcode)
                .Cases("GLOBAL_LOAD_DWORD", "GLOBAL_LOAD_DWORDX2", "GLOBAL_LOAD_DWORDX2_SADDR",
                       "GLOBAL_LOAD_USHORT", "GLOBAL_STORE_DWORD", true)
                .Cases("DS_READ_B64_gfx9", "DS_READ_U16_gfx9", "DS_WRITE_B16_gfx9", "DS_WRITE_B64_gfx9", true)
                .Cases("S_LOAD_DWORD_IMM", "S_LOAD_DWORD_SGPR_IMM", "S_LOAD_DWORDX2_IMM",
                       "S_LOAD_DWORDX2_IMM_ec", "S_LOAD_DWORDX2_SGPR_IMM_ec",
                       "S_LOAD_DWORDX4_IMM_ec", "S_LOAD_DWORDX8_IMM_ec", true)
                .Cases("S_AND_SAVEEXEC_B64", "S_OR_SAVEEXEC_B64", true)
                .Cases("S_BARRIER", "S_ENDPGM", "S_WAITCNT", "S_WAITCNT_lds_direct", true)
                .Default(false);
            if (!supported && (instruction.mayLoadOrStore() || instruction.hasUnmodeledSideEffects()
                               || instruction.isInlineAsm() || instruction.isCall()
                               || opcode.starts_with("S_WAIT") || opcode.starts_with("S_MEM")
                               || opcode.starts_with("S_DCACHE") || opcode.starts_with("S_SCRATCH")))
                llvm::report_fatal_error(llvm::Twine("Unsupported native wait instruction: ") + opcode);
        }
    }
}

bool is_wide_block(const llvm::MachineBasicBlock& block) {
    return block.getName().ends_with(".wide") || block.getName().ends_with(".wide.odd");
}

struct wait_site {
    llvm::MachineInstr* anchor;
    unsigned ordinal;
    unsigned keep;
    bool materialize_marker = false;
};

struct machine_op {
    llvm::MachineInstr* instruction;
    llvm::BitVector load_defs;
    llvm::SmallVector<unsigned, 16> touched;
    unsigned ordinal = 0;
    unsigned existing_wait = vmcnt_max;
    bool scalar_memory = false;
    bool produces = false;
    bool materialize_marker = false;

    bool touches(const llvm::BitVector& pending_defs) const {
        return !pending_defs.empty() && llvm::any_of(touched, [&](unsigned unit) {
            return pending_defs.test(unit);
        });
    }
};

// Port of StinkyTofu's PerPredQueue, mergeFromPredecessors and waitToDrain
// for gfx90a counters. LLVM owns the CFG and physical register units.
struct predecessor_queue {
    const llvm::MachineBasicBlock* predecessor = nullptr;
    std::vector<const machine_op*> operations;
    bool operator==(const predecessor_queue&) const = default;
};

using queues = std::vector<predecessor_queue>;

// Scalar returns can retire out of order on the same gfx90a LGKM counter.
// A nonzero wait cannot identify completed producers on such a path.
bool has_scalar_memory(const predecessor_queue& queue) {
    return std::any_of(queue.operations.begin(), queue.operations.end(),
                       [](const auto* op) { return op->scalar_memory; });
}

void drain(queues& pending, unsigned keep) {
    for (auto& queue : pending)
        if (queue.operations.size() > keep && (keep == 0 || !has_scalar_memory(queue)))
            queue.operations.erase(queue.operations.begin(), queue.operations.end() - keep);
}

queues transfer(const std::vector<machine_op>& body, queues pending, unsigned limit,
                std::vector<wait_site>* plan = nullptr) {
    for (const auto& op : body) {
        if (op.existing_wait != limit) {
            if (op.materialize_marker && plan &&
                std::any_of(pending.begin(), pending.end(), [](const auto& queue) {
                    return !queue.operations.empty();
                }))
                plan->push_back({op.instruction, op.ordinal, op.existing_wait, true});
            drain(pending, op.existing_wait);
            continue;
        }
        unsigned keep = limit;
        for (const auto& queue : pending) {
            // A consumer can read several LDS results. Waiting for the newest
            // matching producer also drains any older result on this path.
            const auto producer = std::find_if(queue.operations.rbegin(), queue.operations.rend(),
                                               [&](const auto* pending_op) {
                                                   return op.touches(pending_op->load_defs);
                                               });
            if (producer != queue.operations.rend())
                keep = std::min(keep, has_scalar_memory(queue) ? 0u
                                           : unsigned(producer - queue.operations.rbegin()));
        }
        if (keep != limit) {
            drain(pending, keep);
            if (plan)
                plan->push_back({op.instruction, op.ordinal, keep});
        }
        if (op.produces) {
            for (auto& queue : pending) {
                if (queue.operations.size() >= limit) {
                    // K0 can issue more LDS stores than the counter holds.
                    // An oldest store has no register result for this analysis.
                    if (limit != lgkmcnt_max || op.scalar_memory || has_scalar_memory(queue)
                        || queue.operations.front()->load_defs.any())
                        llvm::report_fatal_error("Queue saturation is outside the gfx90a wait adapter");
                    queue.operations.erase(queue.operations.begin());
                }
                queue.operations.push_back(&op);
            }
        }
    }
    return pending;
}

// VMEM returns in order for the supported gfx90a instructions. At a
// join, each depth records the registers that might still be produced at
// that depth. A wait discards all depths it guarantees have completed.
struct vmem_scoreboard {
    std::vector<llvm::BitVector> depths;

    void merge(const vmem_scoreboard& other) {
        if (depths.size() < other.depths.size())
            depths.resize(other.depths.size());
        for (size_t i = 0; i < other.depths.size(); ++i)
            depths[i] |= other.depths[i];
    }

    bool operator==(const vmem_scoreboard&) const = default;
};

vmem_scoreboard transfer_vmem(const std::vector<machine_op>& body, vmem_scoreboard pending,
                              std::vector<wait_site>& plan) {
    auto& depths = pending.depths;
    // A conservative union skips depth scans when no pending result can match.
    llvm::BitVector maybe_pending;
    for (const auto& definitions : depths)
        maybe_pending |= definitions;
    for (const auto& op : body) {
        unsigned keep = op.existing_wait;
        if (keep != vmcnt_max) {
            if (op.materialize_marker && depths.size() > keep)
                plan.push_back({op.instruction, op.ordinal, keep, true});
        } else if (!depths.empty() && op.touches(maybe_pending)) {
            for (unsigned depth = 0; depth < depths.size(); ++depth)
                if (op.touches(depths[depth])) {
                    keep = depth;
                    plan.push_back({op.instruction, op.ordinal, keep});
                    break;
                }
        }
        if (depths.size() > keep) {
            depths.resize(keep);
            if (keep == 0)
                maybe_pending.reset();
        }
        if (op.produces) {
            maybe_pending |= op.load_defs;
            // Issuing a new operation at capacity requires the oldest to retire.
            if (depths.size() == vmcnt_max)
                depths.pop_back();
            depths.insert(depths.begin(), op.load_defs);
        }
    }
    return pending;
}

std::vector<wait_site> plan_waits(llvm::MachineFunction& function, counter kind, bool full = false) {
    const auto limit = max_keep(kind);
    const bool vmem = kind == counter::vmem;
    const bool wide_only = vmem && !full;
    const auto& tii = *function.getSubtarget().getInstrInfo();
    const auto& tri = *function.getSubtarget().getRegisterInfo();
    auto& entry = function.front();
    const auto block_count = function.getNumBlockIDs();
    llvm::BitVector scope(block_count);
    std::vector<const llvm::MachineBasicBlock*> work;
    const auto add_to_scope = [&](const llvm::MachineBasicBlock& block) {
        const auto index = block.getNumber();
        if (!scope.test(index)) {
            scope.set(index);
            work.push_back(&block);
        }
    };
    for (const auto& block : function)
        if (!wide_only || is_wide_block(block))
            add_to_scope(block);
    if (work.empty())
        llvm::report_fatal_error("The gfx90a wait adapter requires a wide staging path");
    for (size_t index = 0; index < work.size(); ++index)
        for (const auto* pred : work[index]->predecessors())
            add_to_scope(*pred);
    if (!scope.test(entry.getNumber()))
        llvm::report_fatal_error("The K0 wide staging path is unreachable");

    std::vector<std::vector<machine_op>> bodies(block_count);
    for (auto& block : function) {
        if (!scope.test(block.getNumber()))
            continue;
        auto& body = bodies[block.getNumber()];
        body.reserve(block.size());
        unsigned ordinal = 0;
        for (auto& instruction : block) {
            const auto opcode = tii.getName(instruction.getOpcode());
            if (instruction.isMetaInstruction() || opcode == "S_WAITCNT_lds_direct")
                continue;
            if (opcode == "S_WAITCNT" || opcode == "S_WAITCNT_soft") {
                const auto packed = static_cast<unsigned>(instruction.getOperand(0).getImm());
                const auto keep = vmem ? decode_vmcnt(packed) : (packed >> 8) & lgkmcnt_max;
                if (keep != limit) {
                    const auto next = instruction.getNextNode();
                    const auto barrier = next && tii.getName(next->getOpcode()) == "S_WAITCNT_lds_direct"
                        ? next->getNextNode() : nullptr;
                    const bool marker = opcode == "S_WAITCNT_soft" && keep == 0 &&
                        (full || (!vmem && barrier && tii.getName(barrier->getOpcode()) == "S_BARRIER"));
                    body.push_back({&instruction, {}, {}, ordinal, keep, false, false, marker});
                }
                continue;
            }
            const bool load = opcode.starts_with("GLOBAL_LOAD_") && !opcode.contains("LDS");
            const bool scalar = opcode.starts_with("S_LOAD_") || opcode.starts_with("S_BUFFER_LOAD_");
            const bool lds_read = opcode.starts_with("DS_READ_");
            const bool lds_write = opcode.starts_with("DS_WRITE_");
            const bool store = full && opcode.starts_with("GLOBAL_STORE_");
            if (vmem && !load && !store && (opcode.starts_with("GLOBAL_") || opcode.starts_with("BUFFER_")
                       || opcode.starts_with("TBUFFER_") || opcode.starts_with("FLAT_")
                       || opcode.starts_with("IMAGE_") || opcode.starts_with("SCRATCH_")
                       || opcode.starts_with("DS_DIRECT") || opcode.starts_with("S_SENDMSG")))
                llvm::report_fatal_error(llvm::Twine("Unsupported VMEM instruction: ") + opcode);
            if (!vmem && ((opcode.starts_with("DS_") && !lds_read && !lds_write)
                       || opcode.starts_with("FLAT_") || opcode.starts_with("S_STORE_")
                       || opcode.starts_with("S_BUFFER_STORE_") || opcode.starts_with("S_ATOMIC_")
                       || opcode.starts_with("S_SENDMSG")))
                llvm::report_fatal_error(llvm::Twine("Unsupported LGKM instruction: ") + opcode);
            const bool read = vmem ? load : scalar || lds_read;
            machine_op op{&instruction, llvm::BitVector(read ? tri.getNumRegUnits() : 0),
                          {}, ordinal++, limit, !vmem && scalar,
                          read || (vmem ? store : lds_write)};
            for (const auto& operand : instruction.operands()) {
                if (!operand.isReg() || !operand.getReg() || (operand.isUse() && operand.isUndef()))
                    continue;
                const auto reg = physical_register(operand, tri);
                for (const auto unit : tri.regunits(reg)) {
                    op.touched.push_back(static_cast<unsigned>(unit));
                    if (read && operand.isDef())
                        op.load_defs.set(static_cast<unsigned>(unit));
                }
            }
            if (read && op.load_defs.none())
                llvm::report_fatal_error("Load without a physical destination in the gfx90a wait adapter");
            body.push_back(std::move(op));
        }
    }

    if (vmem && full) {
        std::vector<std::optional<vmem_scoreboard>> exits(block_count);
        const auto incoming = [&](const llvm::MachineBasicBlock& block) -> std::optional<vmem_scoreboard> {
            std::optional<vmem_scoreboard> pending;
            if (&block == &entry)
                pending.emplace();
            for (const auto* pred : block.predecessors()) {
                if (const auto& exit = exits[pred->getNumber()]) {
                    if (pending)
                        pending->merge(*exit);
                    else
                        pending = exit;
                }
            }
            return pending;
        };
        // A block needs another pass only when a predecessor's exit state changes.
        llvm::BitVector dirty(function.getNumBlockIDs());
        dirty.set(entry.getNumber());
        std::vector<std::vector<wait_site>> block_plans(function.getNumBlockIDs());
        for (unsigned iteration = 0; iteration < 256; ++iteration) {
            for (const auto& block : function) {
                if (!dirty.test(block.getNumber()))
                    continue;
                dirty.reset(block.getNumber());
                auto pending = incoming(block);
                if (!pending)
                    continue;
                auto& block_plan = block_plans[block.getNumber()];
                block_plan.clear();
                auto outgoing = transfer_vmem(bodies[block.getNumber()], std::move(*pending), block_plan);
                auto& exit = exits[block.getNumber()];
                if (!exit || *exit != outgoing) {
                    exit = std::move(outgoing);
                    for (const auto* successor : block.successors())
                        dirty.set(successor->getNumber());
                }
            }
            if (dirty.none()) {
                std::vector<wait_site> plan;
                for (const auto& block : function) {
                    const auto& block_plan = block_plans[block.getNumber()];
                    plan.insert(plan.end(), block_plan.begin(), block_plan.end());
                }
                return plan;
            }
        }
        llvm::report_fatal_error("VMEM wait scores failed to converge");
    }

    std::vector<std::optional<queues>> exits(block_count);
    const auto incoming = [&](const llvm::MachineBasicBlock& block) {
        queues pending;
        if (&block == &entry)
            pending.emplace_back();
        for (const auto* pred : block.predecessors()) {
            const auto& exit = exits[pred->getNumber()];
            if (!exit)
                continue;
            for (const auto& old : *exit) {
                predecessor_queue seeded{pred, old.operations};
                if (std::find(pending.begin(), pending.end(), seeded) == pending.end())
                    pending.push_back(std::move(seeded));
            }
        }
        return pending;
    };

    llvm::BitVector dirty(block_count);
    dirty.set(entry.getNumber());
    for (unsigned iteration = 0; iteration < 256; ++iteration) {
        for (const auto& block : function) {
            const auto index = block.getNumber();
            if (!dirty.test(index))
                continue;
            dirty.reset(index);
            auto pending = incoming(block);
            if (pending.empty())
                continue;
            auto outgoing = transfer(bodies[index], std::move(pending), limit);
            auto& exit = exits[index];
            if (!exit || *exit != outgoing) {
                exit = std::move(outgoing);
                for (const auto* successor : block.successors())
                    if (scope.test(successor->getNumber()))
                        dirty.set(successor->getNumber());
            }
        }
        if (dirty.any())
            continue;
        std::vector<wait_site> plan;
        for (const auto& block : function) {
            if (wide_only && !is_wide_block(block))
                continue;
            if (!exits[block.getNumber()]) {
                if (wide_only)
                    llvm::report_fatal_error("The analysis did not visit a K0 wide block");
                continue;
            }
            transfer(bodies[block.getNumber()], incoming(block), limit, &plan);
        }
        return plan;
    }
    llvm::report_fatal_error("LGKM or wide VMEM wait queues failed to converge");
}

// Exercise the planner on physical MachineInstrs at its normal pass boundary.
// The fixture is removed before the real function is analyzed or emitted.
void check_native_fixture(llvm::MachineFunction& function, llvm::StringRef fixture) {
    auto& entry = function.front();
    const auto original = entry.begin();
    const auto& tii = *function.getSubtarget().getInstrInfo();
    const auto& tri = *function.getSubtarget().getRegisterInfo();
    const auto build = [&](llvm::StringRef name) {
        for (unsigned opcode = 0; opcode < tii.getNumOpcodes(); ++opcode)
            if (tii.getName(opcode) == name)
                return llvm::BuildMI(entry, original, llvm::DebugLoc(), tii.get(opcode));
        llvm::report_fatal_error(llvm::Twine("Missing fixture opcode: ") + name);
    };
    const bool scalar_partial = fixture == "scalar-partial-wait";
    if (!scalar_partial && fixture != "vmem-store-depth") {
        if (fixture == "partial-lgkm-soft-wait")
            build("S_WAITCNT_soft").addImm(0xC17F);
        else if (fixture == "partial-vmem-soft-wait")
            build("S_WAITCNT_soft").addImm(0x0F71);
        else
            build(fixture);
        check_native_instructions(function);
        llvm::report_fatal_error("Native wait adapter accepted an unsupported fixture");
    }

    const auto reg = [&](llvm::StringRef name) {
        for (unsigned number = 1; number < tri.getNumRegs(); ++number)
            if (name == tri.getName(number))
                return llvm::Register(number);
        llvm::report_fatal_error(llvm::Twine("Missing fixture register: ") + name);
    };
    llvm::MachineInstr* consumer;
    if (scalar_partial) {
        const auto first = reg("SGPR0");
        const auto second = reg("SGPR1");
        const auto base = reg("SGPR4_SGPR5");
        build("S_LOAD_DWORD_IMM").addReg(first, llvm::RegState::Define).addReg(base).addImm(0).addImm(0);
        build("S_LOAD_DWORD_IMM").addReg(second, llvm::RegState::Define).addReg(base).addImm(4).addImm(0);
        build("S_WAITCNT").addImm(0xC17F); // lgkmcnt(1)
        consumer = build("S_MOV_B32").addReg(reg("SGPR2"), llvm::RegState::Define).addReg(first).getInstr();
    } else {
        const auto loaded = reg("VGPR0");
        const auto address = reg("VGPR1_VGPR2");
        build("GLOBAL_LOAD_DWORD").addReg(loaded, llvm::RegState::Define).addReg(address).addImm(0).addImm(0);
        build("GLOBAL_STORE_DWORD").addReg(address).addReg(reg("VGPR3")).addImm(4).addImm(0);
        consumer = build("V_MOV_B32_e32").addReg(reg("VGPR4"), llvm::RegState::Define).addReg(loaded).getInstr();
        build("S_WAITCNT").addImm(0x0F70); // vmcnt(0)
    }
    check_native_instructions(function);
    const auto plan = plan_waits(function, scalar_partial ? counter::lgkm : counter::vmem, true);
    const unsigned required_count = scalar_partial ? 0 : 1;
    if (std::none_of(plan.begin(), plan.end(), [&](const auto& site) {
            return site.anchor == consumer && site.keep == required_count && !site.materialize_marker;
        }))
        llvm::report_fatal_error(scalar_partial ? "Scalar consumer requires lgkmcnt(0) after a partial wait"
                                                : "VMEM consumer requires vmcnt(1) after an intervening store");
    entry.erase(entry.begin(), original);
    llvm::errs() << "Checked native wait fixture: " << fixture << '\n';
}

struct wait_audit {
    llvm::json::Array vmem, lgkm, lgkm_markers;
};

wait_audit insert_waits(llvm::MachineFunction& function, const std::vector<wait_site>& vmem,
                        const std::vector<wait_site>& lgkm) {
    const auto& tii = *function.getSubtarget().getInstrInfo();
    unsigned opcode = 0;
    while (opcode < tii.getNumOpcodes() && tii.getName(opcode) != "S_WAITCNT")
        ++opcode;
    if (opcode == tii.getNumOpcodes())
        llvm::report_fatal_error("Cannot find the gfx90a wait opcode");

    wait_audit audit;
    std::map<llvm::MachineInstr*, unsigned> packed_waits;
    llvm::SmallPtrSet<llvm::MachineInstr*, 32> seen;
    for (const auto& site : vmem) {
        if (!seen.insert(site.anchor).second)
            llvm::report_fatal_error("Duplicate VMEM wait site in the gfx90a wait plan");
        // Leave expcnt and lgkmcnt at their maxima.
        if (site.materialize_marker)
            site.anchor->setDesc(tii.get(opcode));
        else
            packed_waits.emplace(site.anchor, 0x0F70 | (site.keep & 15) | ((site.keep & 48) << 10));
        audit.vmem.push_back(llvm::json::Array{site.anchor->getParent()->getNumber(), site.ordinal, site.keep});
    }
    // Different counters may contribute to the same packed wait.
    seen.clear();
    for (const auto& site : lgkm) {
        if (!seen.insert(site.anchor).second)
            llvm::report_fatal_error("Duplicate LGKM wait site in the gfx90a wait plan");
        if (site.materialize_marker) {
            // Keep the marker's packed counters and position. Only materialize the wait.
            site.anchor->setDesc(tii.get(opcode));
            audit.lgkm_markers.push_back(llvm::json::Array{site.anchor->getParent()->getNumber(), site.ordinal, site.keep});
            continue;
        }
        auto [packed, unused] = packed_waits.try_emplace(site.anchor, 0xCF7F);
        packed->second = (packed->second & ~0x0F00u) | (site.keep << 8);
        audit.lgkm.push_back(llvm::json::Array{site.anchor->getParent()->getNumber(), site.ordinal, site.keep});
    }
    for (const auto& [anchor, packed] : packed_waits)
        llvm::BuildMI(*anchor->getParent(), *anchor, anchor->getDebugLoc(), tii.get(opcode)).addImm(packed);
    return audit;
}

class wait_pass_through final : public llvm::MachineFunctionPass {
    std::unique_ptr<llvm::FunctionPass> stock;
    const bool native_only = std::getenv("TL_K0_NATIVE_WAIT_PASS");

public:
    explicit wait_pass_through(llvm::FunctionPass* pass)
        : MachineFunctionPass(*const_cast<char*>(static_cast<const char*>(pass->getPassID()))),
          stock(pass) {}

    llvm::StringRef getPassName() const override { return "TensileLite wait pass-through"; }

    bool doInitialization(llvm::Module& module) override {
        if (native_only)
            return MachineFunctionPass::doInitialization(module);
        // Each legacy pass owns its resolver. Both query the same pass manager.
        stock->setResolver(new llvm::AnalysisResolver(getResolver()->getPMDataManager()));
        const bool wrapper_changed = MachineFunctionPass::doInitialization(module);
        const bool stock_changed = stock->doInitialization(module);
        return wrapper_changed || stock_changed;
    }
    bool doFinalization(llvm::Module& module) override {
        return !native_only && stock->doFinalization(module);
    }
    void releaseMemory() override {
        if (!native_only)
            stock->releaseMemory();
    }

private:
    void getAnalysisUsage(llvm::AnalysisUsage& usage) const override {
        stock->getAnalysisUsage(usage);
    }

    bool run_stock(llvm::MachineFunction& function) {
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
        return stock->runOnFunction(function.getFunction());
    }

    bool runOnMachineFunction(llvm::MachineFunction& function) override {
        if (!function.getProperties().hasNoVRegs())
            llvm::report_fatal_error("Wait pass encountered virtual registers");
        const char* audit_path = std::getenv("TL_K0_WAIT_AUDIT");
        const bool audit = audit_path && function.getSubtarget().getCPU() == "gfx90a";
        llvm::json::Array before;
        if (audit)
            before = snapshot(function);
        const auto name = function.getName();
        const bool k0 = name == llvm::StringRef(tensilelite::codegen::k0::kernel_symbol);
        const bool k1 = name == llvm::StringRef(tensilelite::codegen::k1::kernel_symbol);
        const auto kernel = k1 ? "K1" : "K0";
        wait_audit inserted;
        const bool vmem = native_only || std::getenv("TL_K0_STINKY_WAITS");
        const bool lgkm = native_only || std::getenv("TL_K0_STINKY_LGKM");
        if (vmem || lgkm) {
            if (function.getSubtarget().getCPU() != "gfx90a" || !(k0 || (native_only && k1)))
                llvm::report_fatal_error("The wait adapter requires gfx90a K0 or K1");
            if (native_only) {
                if (const char* fixture = std::getenv("TL_K0_NATIVE_WAIT_FIXTURE"))
                    check_native_fixture(function, fixture);
                check_native_instructions(function);
            }
            auto plan = vmem ? plan_waits(function, counter::vmem, native_only) : std::vector<wait_site>{};
            auto lgkm_plan = lgkm ? plan_waits(function, counter::lgkm, native_only) : std::vector<wait_site>{};
            if (vmem && plan.empty())
                llvm::report_fatal_error("No VMEM waits to insert");
            if (const char* tighten = std::getenv("TL_K0_STINKY_TIGHTEN")) {
                auto& chosen = llvm::StringRef(tighten) == "lgkm" ? lgkm_plan : plan;
                const auto site = std::find_if(chosen.begin(), chosen.end(),
                                               [](const auto& wait) { return wait.keep > 0 && !wait.materialize_marker; });
                if (site == chosen.end())
                    llvm::report_fatal_error("No partial wait to tighten");
                site->keep = 0;
            }
            if (lgkm && lgkm_plan.empty())
                llvm::report_fatal_error("No LGKM waits to insert");
            inserted = insert_waits(function, plan, lgkm_plan);
            if (vmem)
                llvm::errs() << "StinkyTofu planned waits inserted=" << inserted.vmem.size() << '\n';
            if (lgkm)
                llvm::errs() << kernel << " LGKM waits inserted=" << inserted.lgkm.size()
                             << " LGKM markers materialized=" << inserted.lgkm_markers.size() << '\n';
        }
        const bool inserted_waits = !inserted.vmem.empty() || !inserted.lgkm.empty() || !inserted.lgkm_markers.empty();
        if (native_only) {
            const auto& tii = *function.getSubtarget().getInstrInfo();
            for (auto& block : function) {
                for (auto it = block.begin(); it != block.end();) {
                    auto& mi = *it++;
                    const auto name = tii.getName(mi.getOpcode());
                    if (name == "S_WAITCNT_soft") {
                        mi.eraseFromParent();
                    } else if (name == "S_WAITCNT_lds_direct") {
                        // The supported kernel has no direct-to-LDS VMEM instructions.
                        mi.eraseFromParent();
                    }
                }
            }
            llvm::errs() << kernel << " stock LLVM wait pass skipped" << '\n';
        }
        const bool changed = !native_only && run_stock(function);
        if (audit) {
            std::error_code error;
            llvm::raw_fd_ostream report(audit_path, error);
            if (error)
                llvm::report_fatal_error("Cannot write the gfx90a wait audit");
            report << llvm::json::Value(llvm::json::Object{{"before", std::move(before)},
                                                        {"after", snapshot(function)}, {"inserted", std::move(inserted.vmem)},
                                                        {"inserted_lgkm", std::move(inserted.lgkm)},
                                                        {"lgkm_markers", std::move(inserted.lgkm_markers)},
                                                        {"stock_wait_pass_ran", !native_only}}) << '\n';
            report.close();
            if (report.has_error())
                llvm::report_fatal_error("Cannot finish the gfx90a wait audit");
        }
        if (!native_only)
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
