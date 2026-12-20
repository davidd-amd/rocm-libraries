// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-amdgpu.hpp"
#include "tile-count-gfx950-bitcode.hpp"
#ifdef TL_ENABLE_LLVM_LDS_PILOT
#include "tile-count-gfx90a-bitcode.hpp"
#include "tile-count-gfx1250-bitcode.hpp"
#include "tile-count-gfx942-bitcode.hpp"
#endif

#include <llvm/ADT/ArrayRef.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/IR/Module.h>
#include <llvm/LTO/LTO.h>
#include <llvm/Support/MemoryBufferRef.h>

#include <stdexcept>
#include <vector>

namespace tensilelite::codegen {
namespace {

constexpr llvm::StringLiteral tile_count_name("tensilelite_tile_count");

llvm::ArrayRef<unsigned char> tile_count_bitcode(llvm::StringRef processor) {
    if (processor == "gfx950")
        return tile_count_gfx950_bitcode;
#ifdef TL_ENABLE_LLVM_LDS_PILOT
    if (processor == "gfx90a")
        return tile_count_gfx90a_bitcode;
    if (processor == "gfx942")
        return tile_count_gfx942_bitcode;
    if (processor == "gfx1250")
        return tile_count_gfx1250_bitcode;
#endif
    throw std::invalid_argument("No tile-count bitcode for " + processor.str());
}

void add_module(llvm::lto::LTO& linker, llvm::MemoryBufferRef buffer,
                llvm::StringRef entry, bool kernel_module, bool expects_tile_count)
{
    auto file = llvm::lto::InputFile::create(buffer);
    if (!file)
        throw std::runtime_error(llvm::toString(file.takeError()));

    std::vector<llvm::lto::SymbolResolution> resolutions;
    bool found_entry = false;
    bool found_tile_count = false;
    for (const auto& symbol : (*file)->symbols()) {
        llvm::lto::SymbolResolution resolution;
        if (symbol.getName() == entry && kernel_module && !symbol.isUndefined() && !found_entry) {
            found_entry = true;
            resolution.Prevailing = true;
            resolution.VisibleToRegularObj = true;
            resolution.ExportDynamic = true;
        } else if (expects_tile_count && symbol.getName() == tile_count_name &&
                   symbol.isUndefined() == kernel_module && !found_tile_count) {
            found_tile_count = true;
            resolution.Prevailing = !symbol.isUndefined();
            resolution.FinalDefinitionInLinkageUnit = true;
        } else {
            throw std::runtime_error("Unexpected device LTO symbol: " + symbol.getName().str());
        }
        resolutions.push_back(resolution);
    }
    if (found_entry != kernel_module || found_tile_count != expects_tile_count)
        throw std::runtime_error("Unexpected device LTO module interface");
    if (auto error = linker.add(std::move(*file), resolutions))
        throw std::runtime_error(llvm::toString(std::move(error)));
}

}

llvm::Function* declare_tile_count(llvm::Module& module)
{
    auto* word = llvm::Type::getInt32Ty(module.getContext());
    auto* signature = llvm::FunctionType::get(word, {word, word}, false);
    auto* function = llvm::Function::Create(signature, llvm::Function::ExternalLinkage,
                                             tile_count_name, module);
    function->setVisibility(llvm::GlobalValue::HiddenVisibility);
    return function;
}

std::string compile_amdgpu_lto(llvm::Module& module, const llvm::TargetMachine& machine,
                               llvm::StringRef entry, llvm::raw_ostream* optimized_ir)
{
    llvm::SmallVector<char, 0> kernel_bitcode, assembly;
    llvm::raw_svector_ostream bitcode_stream(kernel_bitcode);
    llvm::WriteBitcodeToFile(module, bitcode_stream);
    const bool needs_tile_count = module.getFunction(tile_count_name) != nullptr;

    std::string diagnostics;
    llvm::lto::Config config;
    config.CPU = machine.getTargetCPU().str();
    config.CGOptLevel = machine.getOptLevel();
    config.CGFileType = llvm::CodeGenFileType::AssemblyFile;
    config.VisibilityScheme = llvm::lto::Config::ELF;
    config.ShouldDiscardValueNames = false;
    // Match the full LTO pipeline used by the ROCm device linker at O2.
    config.PTO.LoopVectorization = true;
    config.PTO.SLPVectorization = true;
    config.Options.MCOptions.AsmVerbose = true;
    config.DiagHandler = [&](const llvm::DiagnosticInfo& message) {
        if (message.getSeverity() == llvm::DS_Error) {
            llvm::raw_string_ostream text(diagnostics);
            llvm::DiagnosticPrinterRawOStream printer(text);
            message.print(printer);
            text << '\n';
        }
    };
    if (optimized_ir) {
        config.PostOptModuleHook = [optimized_ir](unsigned, const llvm::Module& linked) {
            linked.print(*optimized_ir, nullptr);
            return true;
        };
    }

    llvm::lto::LTO linker(std::move(config));
    add_module(linker, {{kernel_bitcode.data(), kernel_bitcode.size()}, "kernel.bc"}, entry, true,
               needs_tile_count);
    if (needs_tile_count) {
        const auto helper = tile_count_bitcode(machine.getTargetCPU());
        add_module(linker, {{reinterpret_cast<const char*>(helper.data()), helper.size()}, "tile-count.bc"},
                   entry, false, true);
    }
    auto output = [&](unsigned task, const llvm::Twine&) ->
                      llvm::Expected<std::unique_ptr<llvm::CachedFileStream>> {
        if (task != 0)
            return llvm::createStringError("Expected a single output from full device LTO");
        return std::make_unique<llvm::CachedFileStream>(
            std::make_unique<llvm::raw_svector_ostream>(assembly));
    };
    if (auto error = linker.run(output))
        throw std::runtime_error("Device LTO failed: " + llvm::toString(std::move(error)) + diagnostics);
    if (!diagnostics.empty() || assembly.empty())
        throw std::runtime_error("Device LTO produced no valid assembly: " + diagnostics);

    return {assembly.begin(), assembly.end()};
}

}
