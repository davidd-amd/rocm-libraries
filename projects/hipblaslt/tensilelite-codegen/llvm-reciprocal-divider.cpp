// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-reciprocal-divider.hpp"
#include "llvm-split-count.hpp"

#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/IntrinsicsAMDGPU.h>

namespace tensilelite::codegen {
namespace {
std::string bind(char bank, unsigned number) {
    return "{" + std::string(1, bank) + std::to_string(number) + "}";
}
}

std::pair<llvm::Value*, llvm::Value*> build_llvm_reciprocal_divider(
    llvm::IRBuilder<>& builder, const llvm_split_count_input& in,
    llvm::Value* tiles, llvm::Value* packed_gsu) {
    auto& context = builder.getContext();
    auto* module = builder.GetInsertBlock()->getModule();
    auto* i32 = builder.getInt32Ty();
    auto* i64 = builder.getInt64Ty();
    auto* f32 = builder.getFloatTy();
    auto* void_type = builder.getVoidTy();
    auto* pair_type = llvm::StructType::get(context, {i32, i32});
    auto* reciprocal = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::amdgcn_rcp, {f32});
    auto* multiply = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::amdgcn_mul_u24, {i32});
    auto* read_first_lane = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::amdgcn_readfirstlane, {i32});
    auto* set_inactive = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::amdgcn_set_inactive, {i32});
    auto* lane_compare = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::amdgcn_icmp, {i64, i32});
    auto* write_register = llvm::Intrinsic::getOrInsertDeclaration(module, llvm::Intrinsic::write_register, {i64});
    auto* exec = llvm::MetadataAsValue::get(context, llvm::MDNode::get(context, llvm::MDString::get(context, "exec")));

    const auto quotient_register = bind('v', in.vector_quotient);
    const auto remainder_register = bind('v', in.vector_remainder);
    const auto denominator_register = bind('s', in.remainder);
    const auto count_register = bind('s', in.loop_count);
    const auto config_register = bind('s', in.packed_gsu);

    const auto emit_asm = [&](llvm::Type* result, llvm::ArrayRef<llvm::Type*> inputs,
                              llvm::StringRef assembly, llvm::StringRef constraints,
                              llvm::ArrayRef<llvm::Value*> arguments) {
        auto* signature = llvm::FunctionType::get(result, inputs, false);
        auto* operation = llvm::InlineAsm::get(signature, assembly, constraints, true);
        return builder.CreateCall(signature, operation, arguments);
    };
    const auto pin = [&](llvm::Value* value, const std::string& binding) {
        auto* type = value->getType();
        return emit_asm(type, {type}, "", "=" + binding + ",0", {value});
    };
    const auto set_exec = [&](llvm::Value* mask, llvm::Value* quotient, llvm::Value* remainder) {
        builder.CreateCall(write_register, {exec, mask});
        return emit_asm(pair_type, {i32, i32}, "",
            "=" + quotient_register + ",=" + remainder_register + ",0,1", {quotient, remainder});
    };
    const auto lane_mask = [&](llvm::CmpInst::Predicate predicate, llvm::Value* remainder,
                               llvm::Value* denominator) {
        return builder.CreateCall(lane_compare, {remainder, denominator, builder.getInt32(predicate)});
    };

    emit_asm(void_type, {}, ";; tensilelite reciprocal begin", "", {});
    auto* split_config = pin(packed_gsu, config_register);
    auto* denominator = pin(builder.CreateAnd(split_config, builder.getInt32(in.mask), "divide_splits"),
                            denominator_register);
    auto* divisor_float = pin(builder.CreateUIToFP(denominator, f32), quotient_register);
    auto* reciprocal_splits = pin(builder.CreateCall(reciprocal, {divisor_float}, "reciprocal_splits"),
                                  quotient_register);
    auto* numerator = emit_asm(i32, {i32, f32}, "", "=" + count_register + ",0," + quotient_register,
                              {tiles, reciprocal_splits});
    auto* tiles_float = pin(builder.CreateUIToFP(numerator, f32), remainder_register);
    auto* estimate = pin(builder.CreateFMul(reciprocal_splits, tiles_float), quotient_register);
    auto* quotient = pin(builder.CreateFPToUI(estimate, i32, "estimated_quotient"), quotient_register);
    auto* product = pin(builder.CreateCall(multiply, {quotient, denominator}), remainder_register);
    auto* remainder = pin(builder.CreateSub(numerator, product, "estimated_remainder"), remainder_register);

    // A masked write preserves the inactive lanes of the old physical register.
    auto* equal = set_exec(lane_mask(llvm::CmpInst::ICMP_EQ, remainder, denominator),
                           quotient, remainder);
    auto* equal_quotient = builder.CreateExtractValue(equal, 0);
    auto* equal_remainder = builder.CreateExtractValue(equal, 1);
    auto* rounded_up = pin(builder.CreateAdd(equal_quotient, builder.getInt32(1)), quotient_register);
    auto* zeroed = pin(builder.CreateCall(set_inactive, {builder.getInt32(0), equal_remainder},
                                         "zero_active_remainder"), remainder_register);
    auto* all_lanes = builder.getInt64(-1);
    auto* corrected = set_exec(all_lanes, rounded_up, zeroed);
    auto* corrected_quotient = builder.CreateExtractValue(corrected, 0);
    auto* corrected_remainder = builder.CreateExtractValue(corrected, 1);
    auto* overflow = set_exec(lane_mask(llvm::CmpInst::ICMP_UGT, corrected_remainder, denominator),
                              corrected_quotient, corrected_remainder);
    auto* overflow_quotient = builder.CreateExtractValue(overflow, 0);
    auto* overflow_remainder = builder.CreateExtractValue(overflow, 1);
    auto* rounded_down = pin(builder.CreateSub(overflow_quotient, builder.getInt32(1)), quotient_register);
    auto* correction_product = builder.CreateCall(multiply, {rounded_down, denominator});
    auto* live_product = emit_asm(i32, {i32, i32}, "", "=" + remainder_register + ",0," + remainder_register,
                                  {correction_product, overflow_remainder});
    auto* recalculated = pin(builder.CreateSub(numerator, live_product), remainder_register);
    auto* final = set_exec(all_lanes, rounded_down, recalculated);

    auto* scalar_quotient = pin(builder.CreateCall(read_first_lane, {builder.CreateExtractValue(final, 0)},
                                                   "quotient"), count_register);
    auto* read_remainder = builder.CreateCall(read_first_lane, {builder.CreateExtractValue(final, 1)}, "remainder");
    auto* scalar_remainder = emit_asm(i32, {i32, i32}, "", "=" + denominator_register + ",0," + count_register,
                                      {read_remainder, scalar_quotient});
    auto* outputs = emit_asm(pair_type, {i32, i32}, ";; tensilelite reciprocal end",
                            "=" + count_register + ",=" + denominator_register + ",0,1",
                            {scalar_quotient, scalar_remainder});
    return {builder.CreateExtractValue(outputs, 0), builder.CreateExtractValue(outputs, 1)};
}
}
