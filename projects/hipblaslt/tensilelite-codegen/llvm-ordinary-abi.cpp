// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include <llvm/ADT/StringRef.h>

#include <algorithm>
#include <bit>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned parameter_words = 12;

constexpr unsigned preload_words(kernel::target processor) {
    // gfx90a reserves four user SGPRs for the private-segment buffer.
    if (uses_wave32(matrix_instruction_for(processor)))
        return 0;
    return processor == kernel::target::gfx90a ? 10 : 11;
}

unsigned emitted_unsigned(llvm::StringRef assembly, llvm::StringRef field) {
    const auto value = assembly.split(field).second.split('\n').first.trim();
    unsigned result;
    if (value.getAsInteger(10, result))
        throw std::runtime_error("invalid LLVM kernel property " + field.str());
    return result;
}

}

llvm::Function* create_entry(llvm::Module& module, std::string_view symbol,
                             const kernel::configuration& config, kernel::target processor) {
    const auto layout = config.launch_layout;
    validate_argument_layout(layout);
    constexpr unsigned parameter_bytes = parameter_words * 4;
    if (layout.segment_alignment != 8 || layout.segment_bytes <= parameter_bytes)
        throw std::invalid_argument("invalid LLVM ordinary argument segment");

    auto& context = module.getContext();
    std::vector<llvm::Type*> parameters(parameter_words, llvm::Type::getInt32Ty(context));
    // Twelve dwords put the aligned anonymous tail at byte 48 on both targets.
    parameters.push_back(llvm::ArrayType::get(llvm::Type::getInt64Ty(context),
                                             (layout.segment_bytes - parameter_bytes) / 8));
    auto* signature = llvm::FunctionType::get(llvm::Type::getVoidTy(context), parameters, false);
    auto* function = llvm::Function::Create(signature, llvm::GlobalValue::ExternalLinkage, symbol, module);
    function->setCallingConv(llvm::CallingConv::AMDGPU_KERNEL);
    for (unsigned index = 0; index < preload_words(processor); ++index)
        function->addParamAttr(index, llvm::Attribute::InReg);

    function->addFnAttr("amdgpu-implicitarg-num-bytes", "0");
    function->addFnAttr("amdgpu-no-dispatch-ptr");
    function->addFnAttr("amdgpu-no-queue-ptr");
    function->addFnAttr("amdgpu-no-dispatch-id");
    const auto workgroup = std::to_string(config.max_workgroup_size);
    function->addFnAttr("amdgpu-flat-work-group-size", workgroup + "," + workgroup);
    return function;
}

arguments load_arguments(ir_builder& ir, layout_view layout, llvm::Value* kernarg,
                         llvm::Value* header, llvm::Value* packed_gsu,
                         unsigned maximum_alignment, kernel::epilogue_fields epilogue) {
    const auto value_type = [&](Value type) -> llvm::Type* {
        switch (type) {
        case Value::U32: return ir.getInt32Ty();
        case Value::U64: return ir.getInt64Ty();
        case Value::F32: return ir.getFloatTy();
        default: return ir.getPtrTy(1);
        }
    };
    const auto load = [&](std::string_view name) -> llvm::Value* {
        const auto slot = std::ranges::find_if(layout.slots, [name](const Slot& field) {
            return field.argument.name == name;
        });
        if (slot == layout.slots.end())
            throw std::invalid_argument("missing GEMM argument " + std::string(name));
        const unsigned alignment = std::min({maximum_alignment, bytes(slot->argument.type),
            slot->offset ? (1u << std::countr_zero(slot->offset)) : layout.segment_alignment});
        auto* address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(slot->offset));
        return ir.CreateAlignedLoad(value_type(slot->argument.type), address, llvm::Align(alignment), name);
    };
    const auto output = [&]() -> output_parameters {
        auto* alpha = load("alpha");
        auto* beta = load("beta");
        if (epilogue == kernel::epilogue_fields::alpha_beta) {
            auto* no_pointer = llvm::ConstantPointerNull::get(ir.getPtrTy(1));
            auto* zero = ir.getInt32(0);
            auto* zero_float = llvm::ConstantFP::get(ir.getFloatTy(), 0.0);
            return {alpha, beta, no_pointer, no_pointer, zero, zero, zero, zero_float, zero_float};
        }
        llvm::Value* scalar_scale_a = nullptr;
        llvm::Value* scalar_scale_b = nullptr;
        if (epilogue == kernel::epilogue_fields::scalar_ab) {
            scalar_scale_a = load("AddressScaleA");
            scalar_scale_b = load("AddressScaleB");
        }
        return {alpha, beta, load("AddressScaleAlphaVec"), load("bias"),
                load("biasType"), load("StrideBias"), load("activationType"),
                load("activationAlpha"), load("activationBeta"), scalar_scale_a, scalar_scale_b};
    };
    return {
        header, packed_gsu,
        {load("SizesFree0"), load("SizesFree1"), load("SizesSum0"), load("SizesFree2")},
        {load("A"), load("strideA0"), load("strideA1")},
        {load("B"), load("strideB0"), load("strideB1")},
        {load("C"), load("strideC0"), load("strideC1")},
        {load("D"), load("strideD0"), load("strideD1")},
        output()
    };
}

kernel::generated attach_abi(std::string assembly, std::string_view symbol,
                             const kernel::configuration& config, kernel::target processor,
                             kernarg_abi abi) {
    const auto layout = config.launch_layout;
    // LLVM emits the descriptor and resource declarations after the instructions.
    const auto descriptor = assembly.find("\n\t.amdhsa_kernel ");
    const auto properties_offset = descriptor == std::string::npos ? 0 : descriptor;
    const auto emitted = llvm::StringRef(assembly).drop_front(properties_offset);
    auto symbol_directive = "\t.set " + std::string(symbol);
    // Newer LLVM releases give the resource assignments ELF-local symbols.
    if (!emitted.contains(symbol_directive + ".numbered_sgpr,"))
        symbol_directive = "\t.set .L" + std::string(symbol);
    const bool wave32 = uses_wave32(matrix_instruction_for(processor));
    const ResourceUsage usage{
        emitted_unsigned(emitted, symbol_directive + ".numbered_sgpr,"),
        emitted_unsigned(emitted, symbol_directive + ".num_vgpr,"),
        wave32 ? 0 : emitted_unsigned(emitted, "\t.amdhsa_accum_offset "),
        emitted_unsigned(emitted, symbol_directive + ".num_agpr,")
    };
    const unsigned lds = emitted_unsigned(emitted, "\t.amdhsa_group_segment_fixed_size ");
    const unsigned scratch = emitted_unsigned(emitted, "\t.amdhsa_private_segment_fixed_size ");
    const unsigned workgroup = emitted_unsigned(emitted, "\n    .max_flat_workgroup_size:");
    if (emitted_unsigned(emitted, "\t.amdhsa_user_sgpr_kernarg_segment_ptr ") != 1 ||
        emitted_unsigned(emitted, "\t.amdhsa_system_sgpr_workgroup_id_x ") != 1 ||
        emitted_unsigned(emitted, "\t.amdhsa_system_sgpr_workgroup_id_y ") != 1 ||
        emitted_unsigned(emitted, "\t.amdhsa_system_sgpr_workgroup_id_z ") != 1 ||
        emitted_unsigned(emitted, "\t.amdhsa_system_vgpr_workitem_id ") != 0 ||
        (!wave32 && (emitted_unsigned(emitted, "\t.amdhsa_user_sgpr_kernarg_preload_length ") != preload_words(processor) ||
                     emitted_unsigned(emitted, "\t.amdhsa_user_sgpr_kernarg_preload_offset ") != 0)) ||
        emitted_unsigned(emitted, "\t.amdhsa_kernarg_size ") != layout.segment_bytes ||
        emitted_unsigned(emitted, "\n    .kernarg_segment_size:") != layout.segment_bytes ||
        emitted_unsigned(emitted, "\n    .kernarg_segment_align:") != layout.segment_alignment ||
        emitted_unsigned(emitted, "\n    .wavefront_size:") != (wave32 ? 32u : 64u) ||
        workgroup != config.max_workgroup_size)
        throw std::runtime_error("LLVM output does not match the GEMM launch ABI");

    // LLVM's formal parameters carry the preload contract. Publish the logical host fields
    // from the application layout and retain the target machine's resource declarations.
    constexpr std::string_view metadata_marker = "\t.amdgpu_metadata\n---\n";
    const auto metadata = assembly.find(metadata_marker, properties_offset);
    const auto args_at_start = assembly.find("\n  - .args:\n", metadata);
    const auto args = args_at_start == std::string::npos
        ? assembly.find("\n    .args:\n", metadata) : args_at_start;
    const auto args_end = assembly.find("\n    .group_segment_fixed_size:", args);
    if (metadata == std::string::npos || args == std::string::npos || args_end == std::string::npos)
        throw std::runtime_error("missing LLVM argument metadata");
    std::ostringstream fields;
    argument_metadata(fields, layout, ArgumentMetadataStyle::Reference);
    auto logical_fields = fields.str();
    if (args == args_at_start)
        logical_fields.replace(0, 4, "  - ");
    assembly.replace(args + 1, args_end - args, logical_fields);
    assembly.insert(metadata + metadata_marker.size(), "custom.config:\n  InternalSupportParams:\n    KernArgsVersion: "
        + std::to_string(static_cast<unsigned>(abi)) + "\n");

    return {{std::string(symbol),
             {{layout.slots.begin(), layout.slots.end()}, layout.payload_bytes,
              layout.segment_bytes, layout.segment_alignment},
             usage, lds, scratch, workgroup},
            {"kernel.s", std::move(assembly)}};
}

}
