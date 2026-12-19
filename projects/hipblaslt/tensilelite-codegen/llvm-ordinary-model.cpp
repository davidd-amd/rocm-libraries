// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-k0-routing.hpp"
#include "llvm-amdgpu.hpp"
#include "llvm-ordinary.hpp"
#ifdef TL_ENABLE_LLVM_LDS_PILOT
#include "llvm-lds-reduction.hpp"
#endif
#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"

#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>

namespace {

namespace ordinary = tensilelite::codegen::llvm_ordinary;
namespace kernel = tensilelite::kernel;

enum class probe { operands, output, reduction_step, lds_stage, lds_read };

void emit_lane(llvm::Module& module, const kernel::configuration& config,
               llvm::StringRef name, probe operation)
{
    auto& context = module.getContext();
    ordinary::ir_builder ir(context);
    auto* ptr = ir.getPtrTy();
    auto* word = ir.getInt32Ty();
    std::vector<llvm::Type*> parameters{ptr, word, word};
    if (operation != probe::output)
        parameters.insert(parameters.end(), {ir.getInt64Ty(), ptr, ptr});
    else
        parameters.push_back(ptr);
    auto* type = llvm::FunctionType::get(word, parameters, false);
    auto* function = llvm::Function::Create(type, llvm::Function::ExternalLinkage, name, module);

    auto* entry = llvm::BasicBlock::Create(context, "entry", function);
    auto* skipped = llvm::BasicBlock::Create(context, "skipped", function);
    ir.SetInsertPoint(skipped);
    ir.CreateRet(ir.getInt32(0));
    ir.SetInsertPoint(entry);
    auto* kernarg = function->getArg(0);
    const auto launch_word = [&](unsigned slot) {
        return ir.CreateAlignedLoad(word, ir.CreateGEP(word, kernarg, ir.getInt32(slot)), llvm::Align(4));
    };
    auto* packed_gsu = launch_word(1);
    const auto launch = ordinary::emit_launch(
        ir, config, kernarg, launch_word(0), packed_gsu, launch_word(2), launch_word(3),
        function->getArg(1), function->getArg(2), skipped);
    const auto& lane = launch.lane;
    const auto& size = launch.route.values.size;
    if (operation == probe::reduction_step) {
        const auto split = ordinary::emit_split_plan(
            ir, config, lane, size.k, packed_gsu, ir.CreateLShr(packed_gsu, ir.getInt32(16)));
        const auto step = ordinary::emit_reduction_step(ir, split, function->getArg(3));
        const std::array positions{lane.batch, lane.tile_x, lane.tile_y, lane.split_index};
        for (unsigned i = 0; i < positions.size(); ++i)
            ir.CreateAlignedStore(positions[i], ir.CreateGEP(word, function->getArg(4), ir.getInt32(i)),
                                  llvm::Align(4));
        ir.CreateAlignedStore(step.k_tile, function->getArg(5), llvm::Align(8));
        ir.CreateRet(ir.CreateZExt(step.active, word));
        return;
    }
#ifdef TL_ENABLE_LLVM_LDS_PILOT
    if (operation == probe::lds_stage || operation == probe::lds_read) {
        const auto split = ordinary::emit_split_plan(
            ir, config, lane, size.k, packed_gsu, ir.CreateLShr(packed_gsu, ir.getInt32(16)));
        auto* step = function->getArg(3);
        const auto scheduled = ordinary::emit_reduction_step(ir, split, step);
        auto* active = llvm::BasicBlock::Create(context, "lds.active", function);
        ir.CreateCondBr(scheduled.active, active, skipped);
        ir.SetInsertPoint(active);
        const auto lds = tensilelite::codegen::make_ordinary_lds_layout(config);
        auto* bank = ordinary::lds_bank(ir, lds, function->getArg(4),
                                       ir.CreateUDiv(step, ir.getInt64(2)));
        if (operation == probe::lds_stage) {
            const auto [a, b] = ordinary::emit_launch_operands(ir, launch);
            ordinary::stage_lds(ir, config, lds, size, lane, a, b, function->getArg(2), scheduled.k_tile, bank);
        } else {
            auto* odd = ir.CreateTrunc(step, ir.getInt1Ty());
            const auto input = ordinary::read_lds(ir, config, lds, lane,
                ir.CreateSelect(odd, ir.getInt32(split.matrix_k), ir.getInt32(0)), bank, llvm::Align(2));
            auto* values = function->getArg(5);
            ir.CreateAlignedStore(input.a, values, llvm::Align(2));
            ir.CreateAlignedStore(input.b, ir.CreateGEP(ir.getHalfTy(), values, ir.getInt32(4)), llvm::Align(2));
        }
        ir.CreateRet(ir.getInt32(1));
        return;
    }
#endif
    if (operation == probe::operands) {
        const auto [a, b] = ordinary::emit_launch_operands(ir, launch);
        const auto input = ordinary::emit_operands(ir, size, lane, a, b,
                                                   function->getArg(3));
        llvm::Value* positions[] = {lane.batch, lane.row, lane.operand_column,
                                    lane.output_column, lane.k_lane};
        auto* coordinates = function->getArg(4);
        for (unsigned index = 0; index < std::size(positions); ++index)
            ir.CreateAlignedStore(positions[index],
                                 ir.CreateGEP(word, coordinates, ir.getInt32(index)), llvm::Align(4));
        auto* values = function->getArg(5);
        ir.CreateAlignedStore(input.a, values, llvm::Align(2));
        ir.CreateAlignedStore(input.b, ir.CreateGEP(ir.getHalfTy(), values, ir.getInt32(4)),
                              llvm::Align(2));
    } else {
        auto* vector = llvm::FixedVectorType::get(ir.getFloatTy(), 4);
        auto* accumulator = ir.CreateAlignedLoad(vector, function->getArg(3), llvm::Align(4));
        ordinary::emit_launch_output(ir, launch, accumulator, config);
    }
    ir.CreateRet(ir.getInt32(1));
}

}

int main(int argc, char** argv)
{
    llvm::LLVMContext context;
    llvm::Module module("ordinary-model", context);
    namespace app = tensilelite::app;
    const auto mode = argc >= 2 ? std::string_view(argv[1]) : std::string_view{};
    const auto target_name = argc == 4 ? std::string_view(argv[3]) : std::string_view{};
    const bool cdna_target = mode == "--optimized-device-ir" &&
                             (target_name == "gfx90a" || target_name == "gfx942");
#ifndef TL_ENABLE_LLVM_LDS_PILOT
    if (cdna_target) return 2;
#endif
    if ((argc == 2 || argc == 3 || cdna_target) &&
        (mode == "--device-ir" || mode == "--optimized-device-ir")) {
        auto config = app::k0_configuration;
        auto id = kernel::configuration_id::k0;
        auto selection = argc >= 3 ? std::string_view(argv[2]) : std::string_view{};
        constexpr std::string_view b_k_suffix = "-b-k";
        const bool b_k = selection.ends_with(b_k_suffix);
        if (b_k)
            selection.remove_suffix(b_k_suffix.size());
        constexpr std::string_view mfma32_profile_suffix = "-mfma32-profile";
        if (selection.ends_with(mfma32_profile_suffix)) {
            config = app::k0_32x64_256_mfma32_configuration;
            selection.remove_suffix(mfma32_profile_suffix.size());
        }
        constexpr std::string_view depth64_suffix = "-depth64";
        const bool depth64 = selection.ends_with(depth64_suffix);
        if (depth64)
            selection.remove_suffix(depth64_suffix.size());
        constexpr std::string_view bf16_ab_suffix = "-bf16-ab";
        const bool bf16_ab = selection.ends_with(bf16_ab_suffix);
        if (bf16_ab)
            selection.remove_suffix(bf16_ab_suffix.size());
        constexpr std::string_view bf16_bias_suffix = "-bf16-bias";
        constexpr std::string_view f16_cd_suffix = "-f16-cd";
        constexpr std::string_view bf16_cd_suffix = "-bf16-cd";
        const bool bf16_bias = selection.ends_with(bf16_bias_suffix);
        if (bf16_bias)
            selection.remove_suffix(bf16_bias_suffix.size());
        const bool f16_cd = selection.ends_with(f16_cd_suffix);
        if (f16_cd)
            selection.remove_suffix(f16_cd_suffix.size());
        const bool bf16_cd = selection.ends_with(bf16_cd_suffix);
        if (bf16_cd)
            selection.remove_suffix(bf16_cd_suffix.size());
        if (selection == "k1") {
            config = app::k1_configuration;
            id = kernel::configuration_id::k1;
        } else if (argc == 3 && (selection == "32x64" || selection == "32x64-256" ||
                                 selection == "32x64-256-mfma32" ||
                                 selection == "32x64-256-mfma32-guarded" ||
                                 selection == "32x64-256-mfma32-separate" ||
                                 selection == "32x64-256-mfma32-transpose" ||
                                 selection == "64x32-256-mfma32" || selection == "64x64-256-mfma32" ||
                                 selection == "64x64-256-mfma32-transpose" ||
                                 selection == "64x64-256-mfma32-direct128-p0" ||
                                 selection == "64x64-256-mfma32-direct128-p2" ||
                                 selection == "64x64-256-mfma32-direct128-separate-p1" ||
                                 selection == "64x64-256-mfma32-interleaved128-p1" ||
                                 selection == "64x64-256-mfma32-interleaved128-p2")) {
#ifdef TL_ENABLE_LLVM_LDS_PILOT
            if (selection == "32x64")
                config = app::k0_32x64_configuration;
            else if (selection == "32x64-256")
                config = app::k0_32x64_256_configuration;
            else {
                if (selection.starts_with("64x32"))
                    config = app::k0_64x32_256_mfma32_configuration;
                else if (selection.starts_with("64x64"))
                    config = app::k0_64x64_256_mfma32_configuration;
                else
                    config = app::k0_32x64_256_mfma32_configuration;
                if (selection.ends_with("-guarded"))
                    config.tail_staging = kernel::lds_tail_staging::guarded;
                else if (selection.ends_with("-separate"))
                    config.tail_staging = kernel::lds_tail_staging::separate;
                else if (selection.ends_with("-transpose"))
                    config.transpose_lds_b = true;
                else if (selection.find("-direct128-") != std::string_view::npos ||
                         selection.find("-interleaved128-") != std::string_view::npos) {
                    config.operand_copy = selection.find("-interleaved128-") != std::string_view::npos
                        ? kernel::lds_operand_copy::interleaved_128 : kernel::lds_operand_copy::direct_128;
                    config.prefetch_global_read = static_cast<kernel::global_read_prefetch>(selection.back() - '0');
                    if (selection.find("-separate-") != std::string_view::npos)
                        config.tail_staging = kernel::lds_tail_staging::separate;
                    config.transpose_lds_b = true;
                }
            }
#else
            return 2;
#endif
        } else if (argc >= 3 && selection != "k0") {
#ifdef TL_ENABLE_LLVM_LDS_PILOT
            unsigned mode = 0;
            if (llvm::StringRef(selection).getAsInteger(10, mode) ||
                mode > static_cast<unsigned>(kernel::global_read_prefetch::two_blocks_ahead))
                return 2;
            config.prefetch_global_read = static_cast<kernel::global_read_prefetch>(mode);
#else
            return 2;
#endif
        }
        if (depth64)
            config.depth_u = 64;
        if (b_k)
            config.operands.b = kernel::contiguous_axis::reduction;
        config.enable_bf16_bias = bf16_bias;
        if (bf16_ab)
            config.ab = kernel::ab_format::bf16;
        if (f16_cd)
            config.cd = kernel::cd_format::f16;
        else if (bf16_cd)
            config.cd = kernel::cd_format::bf16;
        if (mode == "--optimized-device-ir") {
            auto processor = kernel::target::gfx950;
            if (target_name == "gfx90a")
                processor = kernel::target::gfx90a;
            else if (target_name == "gfx942")
                processor = kernel::target::gfx942;
            ordinary::generate(processor, id, config, &llvm::outs());
            return 0;
        }
        tensilelite::codegen::set_module_target(module, tensilelite::codegen::amdgpu_triple);
        ordinary::build_kernel(module, "ordinary_device_model", config, nullptr, id);
    } else if (argc == 1) {
        tensilelite::codegen::set_module_target(module, "x86_64-unknown-linux-gnu");
        emit_lane(module, app::k0_configuration, "ordinary_k0_operands", probe::operands);
        emit_lane(module, app::k0_configuration, "ordinary_k0_output", probe::output);
        emit_lane(module, app::k0_configuration, "ordinary_k0_reduction_step", probe::reduction_step);
        emit_lane(module, app::k0_16x16_configuration, "ordinary_16x16_operands", probe::operands);
        emit_lane(module, app::k0_16x16_configuration, "ordinary_16x16_output", probe::output);
#ifdef TL_ENABLE_LLVM_LDS_PILOT
        emit_lane(module, app::k0_configuration, "lds_k0_stage", probe::lds_stage);
        emit_lane(module, app::k0_configuration, "lds_k0_read", probe::lds_read);
        emit_lane(module, app::k0_16x16_configuration, "lds_16x16_stage", probe::lds_stage);
        emit_lane(module, app::k0_16x16_configuration, "lds_16x16_read", probe::lds_read);
#endif
    } else {
        return 2;
    }
    if (llvm::verifyModule(module, &llvm::errs()))
        return 1;
    module.print(llvm::outs(), nullptr);
}
