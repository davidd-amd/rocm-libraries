// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-split-count.hpp"

#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Target/TargetMachine.h>

#include <algorithm>
#include <bit>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>

namespace tensilelite::codegen {
namespace {

constexpr char triple[] = "amdgcn-amd-amdhsa";
constexpr char split_symbol[] = "tl_split_count";
constexpr char begin_marker[] = "; tensilelite split count begin";
constexpr char end_marker[] = "; tensilelite split count end";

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
        std::string error;
        const auto* resolved = llvm::TargetRegistry::lookupTarget(triple, error);
        if (!resolved) throw std::runtime_error(error);
        return resolved;
    }();
    return *target;
}

void build_ir(llvm::Module& module, const llvm_split_count_input& in) {
    llvm::IRBuilder<> builder(module.getContext());
    auto* word = builder.getInt32Ty();
    auto* no_result = builder.getVoidTy();
    auto* inputs = llvm::StructType::get(word, word, word, word);
    auto* function = llvm::Function::Create(llvm::FunctionType::get(no_result, false),
                                           llvm::Function::ExternalLinkage, split_symbol, module);
    function->setCallingConv(llvm::CallingConv::AMDGPU_KERNEL);
    auto& context = module.getContext();
    auto* entry = llvm::BasicBlock::Create(context, "entry", function);
    auto* divide = llvm::BasicBlock::Create(context, "divide", function);
    auto* done = llvm::BasicBlock::Create(context, "done", function);
    const auto marker = [&](llvm::Type* result, llvm::ArrayRef<llvm::Type*> parameters,
                            llvm::StringRef text, llvm::StringRef registers,
                            llvm::ArrayRef<llvm::Value*> values) {
        auto* signature = llvm::FunctionType::get(result, parameters, false);
        return builder.CreateCall(signature, llvm::InlineAsm::get(signature, text, registers, true), values);
    };

    builder.SetInsertPoint(entry);
    auto* regs = marker(inputs, {}, begin_marker, "={s0},={s1},={s2},={s3}", {});
    auto* k = builder.CreateExtractValue(regs, 0, "effective_k");
    auto* packed = builder.CreateExtractValue(regs, 1, "packed_gsu");
    auto* index = builder.CreateExtractValue(regs, 2, "split_index");
    auto* old_remainder = builder.CreateExtractValue(regs, 3, "old_remainder");
    auto* tiles = builder.CreateLShr(k, std::countr_zero(in.depth_u), "whole_tiles");
    auto* splits = builder.CreateAnd(packed, builder.getInt32(in.mask), "split_count");
    builder.CreateCondBr(builder.CreateICmpEQ(splits, builder.getInt32(1)), done, divide);

    builder.SetInsertPoint(divide);
    auto* quotient = builder.CreateUDiv(tiles, splits, "quotient");
    auto* remainder = builder.CreateURem(tiles, splits, "remainder");
    auto* extra = builder.CreateZExt(builder.CreateICmpULT(index, remainder), word);
    auto* local = builder.CreateAdd(quotient, extra, "local_tiles");
    builder.CreateBr(done);

    builder.SetInsertPoint(done);
    auto* count = builder.CreatePHI(word, 2, "loop_count");
    count->addIncoming(tiles, entry);
    count->addIncoming(local, divide);
    auto* remaining = builder.CreatePHI(word, 2, "split_remainder");
    remaining->addIncoming(old_remainder, entry);
    remaining->addIncoming(remainder, divide);
    marker(no_result, {word, word}, end_marker, "{s0},{s1}", {count, remaining});
    builder.CreateRetVoid();
}

std::string emit_fragment(llvm::Module& module, llvm::TargetMachine& machine) {
    llvm::SmallVector<char, 0> bytes;
    llvm::raw_svector_ostream stream(bytes);
    llvm::legacy::PassManager passes;
    if (machine.addPassesToEmitFile(passes, stream, nullptr, llvm::CodeGenFileType::AssemblyFile))
        throw std::runtime_error("LLVM AMDGPU assembly emission is unavailable");
    passes.run(module);
    return std::string(stream.str());
}

bool only_comments(llvm::StringRef text) {
    while (!text.empty()) {
        const auto [line, remaining] = text.split('\n');
        if (!line.split(';').first.trim().empty()) return false;
        text = remaining;
    }
    return true;
}

std::string bind_fragment(llvm::StringRef source, const llvm_split_count_input& in) {
    const auto entry = source.split("tl_split_count:").second;
    const auto [prologue, start] = entry.split(begin_marker);
    const auto [body, end] = start.split(end_marker);
    const auto [epilogue, after] = end.split("s_endpgm");
    if (start.empty() || end.empty() || after.empty() || !only_comments(prologue) || !only_comments(epilogue))
        throw std::runtime_error("LLVM split count emitted code outside its register boundary");

    const auto bind = [&](llvm::StringRef operand) -> std::string {
        unsigned first, last;
        if (operand.consume_front("s[") && operand.consume_back("]")) {
            const auto [low, high] = operand.split(':');
            if (!low.getAsInteger(10, first) && !high.getAsInteger(10, last) &&
                first < last && last < in.scalar_scratch.size() &&
                in.scalar_scratch[last] - in.scalar_scratch[first] == last - first)
                return "s[" + std::to_string(in.scalar_scratch[first]) + ":" +
                       std::to_string(in.scalar_scratch[last]) + "]";
        } else if (operand.consume_front("s")) {
            if (!operand.getAsInteger(10, first) && first < in.scalar_scratch.size())
                return "s" + std::to_string(in.scalar_scratch[first]);
        } else if (operand == "v0") {
            return "v" + std::to_string(in.vector_scratch);
        } else {
            int64_t immediate;
            if (!operand.getAsInteger(0, immediate)) return operand.str();
        }
        throw std::runtime_error("LLVM split count operand exceeds its register boundary");
    };
    const auto label = [](llvm::StringRef value) {
        unsigned index;
        if (!value.consume_front(".LBB0_") || value.getAsInteger(10, index))
            throw std::runtime_error("LLVM split count branch leaves its local region");
        return ".Ltl_split_count_bb" + std::to_string(index);
    };

    // This boundary admits arithmetic and local control flow. In particular it
    // rejects memory, EXEC/VCC operands, spills, and any new registers.
    static constexpr std::array<llvm::StringRef, 21> arithmetic{
        "s_mov_b32", "s_lshr_b32", "s_and_b32", "s_cmp_eq_u32", "s_cmp_lg_u64",
        "s_cmp_ge_u32", "s_cmp_lt_u32", "s_sub_i32", "s_add_i32", "s_addc_u32",
        "s_cselect_b32", "s_cselect_b64", "s_mul_i32", "s_mul_hi_u32", "s_nop",
        "v_cvt_f32_u32_e32", "v_rcp_iflag_f32_e32", "v_mul_f32_e32",
        "v_cvt_u32_f32_e32", "v_readfirstlane_b32", "v_mov_b32_e32"
    };
    std::set<std::string> definitions, destinations;
    std::ostringstream result;
    const auto move = [&](unsigned dest, unsigned from) {
        result << "s_mov_b32 s" << dest << ", s" << from << '\n';
    };
    result << ".Ltl_split_count_begin:\n";
    move(in.scalar_scratch[0], in.effective_k);
    move(in.scalar_scratch[1], in.packed_gsu);
    move(in.scalar_scratch[2], in.split_index);
    move(in.scalar_scratch[3], in.remainder);
    auto remaining = body;
    while (!remaining.empty()) {
        auto [line, next] = remaining.split('\n');
        remaining = next;
        line = line.split(';').first.trim();
        if (line.empty()) continue;
        if (line.consume_back(":")) {
            const auto name = label(line);
            if (!definitions.insert(name).second) throw std::runtime_error("duplicate LLVM split count label");
            result << name << ":\n";
            continue;
        }
        const auto space = line.find_first_of(" \t");
        const auto opcode = line.take_front(space);
        const auto args = line.drop_front(opcode.size()).trim();
        result << opcode.str() << ' ';
        if (opcode == "s_branch" || opcode == "s_cbranch_scc0" || opcode == "s_cbranch_scc1") {
            const auto target = label(args);
            destinations.insert(target);
            result << target;
        } else {
            if (std::ranges::find(arithmetic, opcode) == arithmetic.end())
                throw std::runtime_error("unexpected LLVM split count instruction " + opcode.str());
            llvm::SmallVector<llvm::StringRef, 3> operands;
            args.split(operands, ',');
            for (unsigned i = 0; i < operands.size(); ++i) {
                if (i) result << ", ";
                result << bind(operands[i].trim());
            }
        }
        result << '\n';
    }
    if (!std::ranges::includes(definitions, destinations))
        throw std::runtime_error("LLVM split count has an unresolved branch");
    move(in.loop_count, in.scalar_scratch[0]);
    move(in.saved_loop_count, in.scalar_scratch[0]);
    move(in.remainder, in.scalar_scratch[1]);
    result << ".Ltl_split_count_end:\n";
    return std::move(result).str();
}

void validate(const llvm_split_count_input& in) {
    if (!std::has_single_bit(in.depth_u) || !in.mask || (in.mask & (in.mask + 1)))
        throw std::invalid_argument("LLVM split count requires a power-of-two depth and low-bit split mask");
    std::set<unsigned> scalars{in.effective_k, in.packed_gsu, in.split_index,
                              in.remainder, in.loop_count, in.saved_loop_count};
    scalars.insert(in.scalar_scratch.begin(), in.scalar_scratch.end());
    const auto& s = in.scalar_scratch;
    if (scalars.size() != 12 || *scalars.rbegin() >= 102 || in.vector_scratch >= 256 ||
        s[0] % 4 || s[1] != s[0] + 1 || s[2] != s[0] + 2 || s[3] != s[0] + 3 ||
        s[4] % 2 || s[5] != s[4] + 1)
        throw std::invalid_argument("invalid LLVM split count register boundary");
}

}

std::string lower_llvm_split_count(const llvm_split_count_input& in) {
    validate(in);
    llvm::TargetOptions options;
    std::unique_ptr<llvm::TargetMachine> machine(amdgpu_target().createTargetMachine(
        triple, "gfx950", "+wavefrontsize64", options, std::nullopt));
    if (!machine) throw std::runtime_error("cannot create the LLVM gfx950 target machine");
    llvm::LLVMContext context;
    llvm::Module module(split_symbol, context);
    module.setDataLayout(machine->createDataLayout());
    module.setTargetTriple(triple);
    build_ir(module, in);
    std::string errors;
    llvm::raw_string_ostream diagnostics(errors);
    if (llvm::verifyModule(module, &diagnostics))
        throw std::runtime_error("invalid LLVM split count IR: " + errors);
    return bind_fragment(emit_fragment(module, *machine), in);
}

}
