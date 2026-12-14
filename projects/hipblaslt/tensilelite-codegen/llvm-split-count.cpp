// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-split-count.hpp"
#include "llvm-divider-schedule.hpp"
#include "llvm-reciprocal-divider.hpp"

#include <llvm-c/Core.h>
#include <llvm/CodeGen/CodeGenTargetMachineImpl.h>
#include <llvm/CodeGen/MachineFunctionPass.h>
#include <llvm/CodeGen/MachineInstrBuilder.h>
#include <llvm/CodeGen/MachineModuleInfo.h>
#include <llvm/CodeGen/TargetInstrInfo.h>
#include <llvm/CodeGen/TargetPassConfig.h>
#include <llvm/CodeGen/TargetRegisterInfo.h>
#include <llvm/CodeGen/TargetSubtargetInfo.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/InitializePasses.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cctype>
#include <memory>
#include <stdexcept>
#include <vector>

namespace tensilelite::codegen {
namespace {

constexpr char target_triple[] = "amdgcn-amd-amdhsa";
constexpr std::string_view retained_prefix = ";; tensilelite retained ";
constexpr std::array<std::string_view, 2> retained_blocks{"before", "after"};

std::string sreg(unsigned n) {
    return "s" + std::to_string(n);
}

std::string bind(unsigned n) {
    return "{" + sreg(n) + "}";
}

void validate(const llvm_split_count_input& in) {
    const std::array registers{in.effective_k, in.packed_gsu, in.loop_count, in.saved_loop_count,
                               in.split_index, in.remainder, in.scratch};
    for (std::size_t i = 0; i < registers.size(); ++i) {
        if (registers[i] >= 102 ||
            std::find(registers.begin(), registers.begin() + i, registers[i]) != registers.begin() + i)
            throw std::invalid_argument("LLVM split count requires distinct gfx950 scalar registers");
    }
    if (in.depth_u < 2 || !std::has_single_bit(in.depth_u) || !in.mask || (in.mask & (in.mask + 1)))
        throw std::invalid_argument("LLVM split count requires a power-of-two depth and low-bit split mask");
    if (in.vector_quotient >= 256 || in.vector_remainder >= 256 || in.vector_quotient == in.vector_remainder)
        throw std::invalid_argument("LLVM split count requires distinct gfx950 vector scratch registers");
    if (in.symbol.empty() ||
        in.symbol.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != in.symbol.npos ||
        (in.symbol.front() >= '0' && in.symbol.front() <= '9'))
        throw std::invalid_argument("LLVM split count requires a valid kernel symbol");
    for (const auto body : {in.preceding_body, in.following_body}) {
        if (body.find(retained_prefix) != body.npos)
            throw std::invalid_argument("LLVM split count body contains a reserved marker");
    }
}

std::string retained(std::string_view name, std::string_view body) {
    const auto label = std::string(retained_prefix) + std::string(name);
    std::string code = label + " begin\n";
    for (const char byte : body) {
        // InlineAsm uses a doubled dollar to print a literal dollar.
        if (byte == '$') code += '$';
        code += byte;
    }
    return code + "\n" + label + " end";
}

const llvm::Target& amdgpu_target() {
    static const auto* target = [] {
        unsigned major, minor, patch;
        LLVMGetVersion(&major, &minor, &patch);
        if (major != 20 || minor != 1 || patch != 2)
            throw std::runtime_error("LLVM split count requires LLVM 20.1.2");
        LLVMInitializeAMDGPUTargetInfo();
        LLVMInitializeAMDGPUTarget();
        LLVMInitializeAMDGPUTargetMC();
        LLVMInitializeAMDGPUAsmPrinter();
        auto& registry = *llvm::PassRegistry::getPassRegistry();
        llvm::initializeCore(registry);
        llvm::initializeCodeGen(registry);
        std::string error;
        const auto* resolved = llvm::TargetRegistry::lookupTarget(target_triple, error);
        if (!resolved) throw std::runtime_error(error);
        return resolved;
    }();
    return *target;
}

void build_ir(llvm::Module& module, const llvm_split_count_input& in) {
    auto& context = module.getContext();
    llvm::IRBuilder<> builder(context);
    const auto i32 = builder.getInt32Ty();
    const auto void_type = builder.getVoidTy();
    const auto kernel_type = llvm::FunctionType::get(void_type, false);
    auto* kernel = llvm::Function::Create(kernel_type, llvm::Function::ExternalLinkage,
                                         llvm::StringRef(in.symbol), module);
    kernel->setCallingConv(llvm::CallingConv::AMDGPU_KERNEL);
    auto* entry = llvm::BasicBlock::Create(context, "entry", kernel);
    auto* divide = llvm::BasicBlock::Create(context, "split", kernel);
    auto* done = llvm::BasicBlock::Create(context, "done", kernel);

    const auto inline_asm = [&](llvm::Type* type, llvm::ArrayRef<llvm::Type*> parameters,
                                llvm::StringRef instructions, llvm::StringRef constraints,
                                llvm::ArrayRef<llvm::Value*> arguments) {
        const auto signature = llvm::FunctionType::get(type, parameters, false);
        return builder.CreateCall(signature, llvm::InlineAsm::get(signature, instructions, constraints, true),
                                  arguments);
    };
    const auto read = [&](unsigned reg, llvm::StringRef name) {
        auto* value = inline_asm(i32, {}, "", "=" + bind(reg), {});
        value->setName(name);
        return value;
    };
    const auto write = [&](llvm::Value* value, unsigned reg) {
        inline_asm(void_type, {i32}, "", bind(reg), {value});
    };

    builder.SetInsertPoint(entry);
    inline_asm(void_type, {}, retained(retained_blocks[0], in.preceding_body), "", {});
    auto* k = read(in.effective_k, "effective_k");
    auto* gsu = read(in.packed_gsu, "packed_gsu");
    auto* tiles = builder.CreateUDiv(k, builder.getInt32(in.depth_u), "whole_tiles");
    write(tiles, in.loop_count);
    auto* splits = builder.CreateAnd(gsu, builder.getInt32(in.mask), "split_count");
    write(splits, in.scratch);
    auto* single = builder.CreateICmpEQ(splits, builder.getInt32(1), "one_split");
    auto* branch = builder.CreateCondBr(single, done, divide);
    branch->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(context).createBranchWeights(1, 10));

    builder.SetInsertPoint(divide);
    const auto [quotient, remainder] = build_llvm_reciprocal_divider(builder, in, tiles, gsu);
    auto* index = read(in.split_index, "split_index");
    auto* increment = builder.CreateAdd(quotient, builder.getInt32(1), "incremented");
    write(increment, in.scratch);
    auto* receives_extra = builder.CreateICmpULT(index, remainder, "receives_extra");
    auto* local = builder.CreateSelect(receives_extra, increment, quotient, "split_local_loop_count");
    write(local, in.loop_count);
    builder.CreateBr(done);

    builder.SetInsertPoint(done);
    auto* count = builder.CreatePHI(i32, 2, "loop_count");
    count->addIncoming(tiles, entry);
    count->addIncoming(local, divide);
    write(count, in.loop_count);
    inline_asm(void_type, {i32}, retained(retained_blocks[1], in.following_body),
               bind(in.saved_loop_count), {count});
    builder.CreateRetVoid();
}

// Keep two target-equivalent selections in the encodings used by the K0 pin.
// The add's SCC must be dead, and the select's false value must equal its destination.
class preserve_split_encodings : public llvm::MachineFunctionPass {
public:
    static char ID;
    explicit preserve_split_encodings(std::array<unsigned, 2>& changes)
        : MachineFunctionPass(ID), changes_(changes) {}

    bool runOnMachineFunction(llvm::MachineFunction& function) override {
        const auto& info = *function.getSubtarget().getInstrInfo();
        const auto opcode = [&](llvm::StringRef name) -> unsigned {
            for (unsigned i = 0; i < info.getNumOpcodes(); ++i) {
                if (info.getName(i) == name) return i;
            }
            throw std::runtime_error("missing expected LLVM AMDGPU instruction encoding");
        };
        const auto unsigned_add = opcode("S_ADD_U32");
        const auto conditional_move = opcode("S_CMOV_B32");
        const auto& registers = *function.getSubtarget().getRegisterInfo();
        const auto is_scc = [&](const llvm::MachineOperand& operand) {
            return operand.isReg() && operand.getReg().isPhysical() && operand.isImplicit() &&
                   llvm::StringRef(registers.getName(operand.getReg())) == "SCC";
        };
        bool changed = false;
        for (auto& block : function) {
            if (!block.getBasicBlock() || block.getBasicBlock()->getName() != "split") continue;
            for (auto it = block.begin(); it != block.end();) {
                auto& instruction = *it++;
                const auto name = info.getName(instruction.getOpcode());
                if (instruction.getNumOperands() != 4) continue;
                const auto& condition = instruction.getOperand(3);
                if (!is_scc(condition)) continue;

                const auto& destination = instruction.getOperand(0);
                const auto& source = instruction.getOperand(1);
                const auto& other = instruction.getOperand(2);
                if (name == "S_ADD_I32" && other.isImm() && other.getImm() == 1 &&
                    condition.isDef() && condition.isDead()) {
                    auto* replacement =
                        llvm::BuildMI(block, instruction, instruction.getDebugLoc(), info.get(unsigned_add))
                            .add(destination).add(other).add(source).getInstr();
                    auto& replacement_condition = replacement->getOperand(3);
                    if (!is_scc(replacement_condition) || !replacement_condition.isDef())
                        throw std::runtime_error("LLVM unsigned add has an unexpected SCC definition");
                    replacement_condition.setIsDead();
                    instruction.eraseFromParent();
                    ++changes_[0];
                    changed = true;
                } else if (name == "S_CSELECT_B32" && destination.isReg() && other.isReg() &&
                           destination.getReg() == other.getReg() && condition.isUse()) {
                    auto old_destination = other;
                    old_destination.setImplicit();
                    auto* replacement =
                        llvm::BuildMI(block, instruction, instruction.getDebugLoc(), info.get(conditional_move))
                            .add(destination).add(source).add(old_destination).getInstr();
                    auto& replacement_condition = replacement->getOperand(2);
                    if (!is_scc(replacement_condition) || !replacement_condition.isUse())
                        throw std::runtime_error("LLVM conditional move has an unexpected SCC use");
                    replacement_condition.setIsKill(condition.isKill());
                    instruction.eraseFromParent();
                    ++changes_[1];
                    changed = true;
                }
            }
        }
        return changed;
    }

private:
    std::array<unsigned, 2>& changes_;
};
char preserve_split_encodings::ID;

std::string emit(llvm::Module& module, llvm::TargetMachine& machine, const llvm_split_count_input& in) {
    llvm::SmallVector<char, 0> buffer;
    llvm::raw_svector_ostream stream(buffer);
    std::array<unsigned, 2> changes{};
    llvm::legacy::PassManager passes;
    auto* config = machine.createPassConfig(passes);
    auto* module_info = new llvm::MachineModuleInfoWrapperPass(&machine);
    passes.add(config);
    passes.add(module_info);
    if (config->addISelPasses()) throw std::runtime_error("cannot select LLVM AMDGPU instructions");
    config->addMachinePasses();
    config->setInitialized();
    passes.add(preserve_llvm_divider_schedule(in));
    passes.add(new preserve_split_encodings(changes));
    if (machine.addAsmPrinter(passes, stream, nullptr, llvm::CodeGenFileType::AssemblyFile,
                              module_info->getMMI().getContext()))
        throw std::runtime_error("cannot initialize the LLVM AMDGPU assembly printer");
    passes.run(module);
    if (changes != std::array<unsigned, 2>{1, 1})
        throw std::runtime_error("LLVM did not select the expected K0 split count encodings");
    return std::string(stream.str());
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == value.npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

bool same_immediate(std::string_view spelling, unsigned value) {
    const bool hex = spelling.starts_with("0x");
    if (hex) spelling.remove_prefix(2);
    unsigned parsed = 0;
    const auto end = spelling.data() + spelling.size();
    const auto result = std::from_chars(spelling.data(), end, parsed, hex ? 16 : 10);
    return result.ec == std::errc{} && result.ptr == end && parsed == value;
}

void read_instructions(std::string_view assembly, const llvm_split_count_input& in,
                       llvm_split_count_result& result) {
    const auto symbol = assembly.find("\n" + std::string(in.symbol) + ":");
    if (symbol == assembly.npos) throw std::runtime_error("LLVM did not emit the requested kernel function");
    assembly.remove_prefix(symbol + 1);
    const auto body_start = assembly.find('\n');
    if (body_start == assembly.npos) throw std::runtime_error("LLVM omitted the kernel function body");
    assembly.remove_prefix(body_start + 1);
    const std::array original_bodies{in.preceding_body, in.following_body};
    std::string branch_target, join;
    bool in_retained = false, terminated = false;
    std::size_t block = 0, count = 0;
    constexpr std::size_t divider_start = 4;
    const auto divider_end = divider_start + result.divider_opcodes.size();
    const std::array<std::size_t, 2> boundary{0, divider_end + 4};
    const auto loop = sreg(in.loop_count), scratch = sreg(in.scratch), packed_gsu = sreg(in.packed_gsu);
    const auto split_remainder = sreg(in.remainder);
    const auto q = "v" + std::to_string(in.vector_quotient), r = "v" + std::to_string(in.vector_remainder);
    const auto mask = std::to_string(in.mask);

    struct instruction {
        std::string_view opcode;
        std::vector<std::string> operands;
    };
    const std::array expected{
        instruction{"s_lshr_b32", {loop, sreg(in.effective_k), std::to_string(std::countr_zero(in.depth_u))}},
        instruction{"s_and_b32", {scratch, packed_gsu, mask}},
        instruction{"s_cmp_eq_u32", {scratch, "1"}},
        instruction{"s_cbranch_scc1", {}},
        instruction{"s_and_b32", {split_remainder, packed_gsu, mask}},
        instruction{"v_cvt_f32_u32_e32", {q, split_remainder}},
        instruction{"v_rcp_iflag_f32_e32", {q, q}},
        instruction{"v_cvt_f32_u32_e32", {r, loop}},
        instruction{"v_mul_f32_e32", {q, q, r}},
        instruction{"v_cvt_u32_f32_e32", {q, q}},
        instruction{"v_mul_u32_u24_e64", {r, q, split_remainder}},
        instruction{"v_sub_u32_e32", {r, loop, r}},
        instruction{"v_cmpx_eq_u32_e64", {"exec", r, split_remainder}},
        instruction{"v_add_u32_e32", {q, "1", q}},
        instruction{"v_mov_b32_e32", {r, "0"}},
        instruction{"s_mov_b64", {"exec", "-1"}},
        instruction{"v_cmpx_gt_u32_e64", {"exec", r, split_remainder}},
        instruction{"v_sub_u32_e64", {q, q, "1"}},
        instruction{"v_mul_u32_u24_e64", {r, q, split_remainder}},
        instruction{"v_sub_u32_e32", {r, loop, r}},
        instruction{"s_mov_b64", {"exec", "-1"}},
        instruction{"v_readfirstlane_b32", {loop, q}},
        instruction{"v_readfirstlane_b32", {split_remainder, r}},
        instruction{"s_add_u32", {scratch, "1", loop}},
        instruction{"s_cmp_lt_u32", {sreg(in.split_index), split_remainder}},
        instruction{"s_cmov_b32", {loop, scratch}},
        instruction{"s_mov_b32", {sreg(in.saved_loop_count), loop}},
    };
    while (!assembly.empty()) {
        const auto newline = assembly.find('\n');
        const auto line = assembly.substr(0, newline);
        assembly.remove_prefix(line.size() + (newline != assembly.npos));
        auto value = trim(line);
        if (value.starts_with(retained_prefix)) {
            if (block == retained_blocks.size() || count != boundary[block] ||
                value != std::string(retained_prefix) + std::string(retained_blocks[block]) +
                         (in_retained ? " end" : " begin"))
                throw std::runtime_error("LLVM moved a retained K0 block across its instruction boundary");
            if (in_retained) {
                ++block;
            } else {
                const auto expected = original_bodies[block];
                if (!assembly.starts_with(expected) || assembly.size() == expected.size() ||
                    assembly[expected.size()] != '\n')
                    throw std::runtime_error("LLVM changed a retained K0 assembly block");
                assembly.remove_prefix(expected.size() + 1);
            }
            in_retained = !in_retained;
            continue;
        }
        if (in_retained) throw std::runtime_error("LLVM emitted extra code inside a retained K0 block");
        if (value.empty() || value.front() == ';') continue;
        if (value.starts_with(".section")) break;
        if (const auto comment = value.find(';'); comment != value.npos) value = trim(value.substr(0, comment));
        if (value.ends_with(':')) {
            if (!join.empty() || count != expected.size() - 1)
                throw std::runtime_error("LLVM emitted an unexpected K0 split count label");
            join = value.substr(0, value.size()-1);
            continue;
        }
        if (value == "s_endpgm" && count == expected.size() && block == retained_blocks.size() && !terminated) {
            terminated = true;
            continue;
        }
        const auto space = value.find_first_of(" \t");
        if (terminated || count >= expected.size() || space == value.npos)
            throw std::runtime_error("unexpected LLVM split count instruction: " + std::string(value));
        const auto opcode = value.substr(0, space);
        if (opcode != expected[count].opcode)
            throw std::runtime_error("LLVM split count expected " + std::string(expected[count].opcode) +
                                     " but emitted " + std::string(value));
        if (count < divider_start) {
            result.opcodes[count] = opcode;
        } else if (count < divider_end) {
            const auto name = opcode.ends_with("_e32") || opcode.ends_with("_e64") ?
                              opcode.substr(0, opcode.size() - 4) : opcode;
            result.divider_opcodes[count - divider_start] = name;
        } else {
            result.opcodes[count - result.divider_opcodes.size()] = opcode;
        }
        value = trim(value.substr(space));
        if (count == 3) {
            branch_target = value;
        } else {
            for (std::size_t i = 0; i < expected[count].operands.size(); ++i) {
                const auto comma = value.find(',');
                const bool last = i + 1 == expected[count].operands.size();
                const auto operand = trim(value.substr(0, comma));
                const auto& target = expected[count].operands[i];
                if ((last != (comma == value.npos)) ||
                    (operand != target && (!std::isdigit(static_cast<unsigned char>(target.front())) ||
                                           !same_immediate(operand, std::stoul(target)))))
                    throw std::runtime_error("LLVM did not preserve the requested K0 split count operands: " + std::string(line));
                if (!last) value.remove_prefix(comma + 1);
            }
        }
        ++count;
    }
    if (!terminated || in_retained || join.empty() || branch_target != join)
        throw std::runtime_error("LLVM did not preserve the complete K0 split count control flow");
}

}

llvm_split_count_result lower_llvm_split_count(const llvm_split_count_input& in) {
    validate(in);
    llvm::TargetOptions options;
    std::unique_ptr<llvm::TargetMachine> machine(amdgpu_target().createTargetMachine(
        target_triple, "gfx950", "+wavefrontsize64", options, std::nullopt));
    if (!machine) throw std::runtime_error("cannot create the LLVM gfx950 target machine");

    llvm::LLVMContext context;
    llvm::Module module(llvm::StringRef(in.symbol), context);
    module.setDataLayout(machine->createDataLayout());
    module.setTargetTriple(target_triple);
    build_ir(module, in);
    std::string errors;
    llvm::raw_string_ostream diagnostics(errors);
    if (llvm::verifyModule(module, &diagnostics))
        throw std::runtime_error("invalid LLVM split count IR: " + errors);

    llvm_split_count_result result;
    if (in.capture_ir) {
        llvm::raw_string_ostream ir(result.ir);
        module.print(ir, nullptr);
    }
    read_instructions(emit(module, *machine, in), in, result);
    return result;
}

}
