// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-tile-count.hpp"

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>

#include <bit>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace tensilelite::codegen {
namespace {

constexpr char target_triple[]="amdgcn-amd-amdhsa";
constexpr char function_name[]="tensilelite_tile_count";

template<auto Dispose, class T>
auto own(T* pointer) {
    return std::unique_ptr<T,decltype(Dispose)>(pointer,Dispose);
}

[[noreturn]] void fail(std::string_view operation,const char* detail=nullptr) {
    std::string message(operation);
    if(detail && *detail) message+=": "+std::string(detail);
    throw std::runtime_error(message);
}

LLVMTargetRef amdgpu_target() {
    static const auto target=[] {
        unsigned major,minor,patch;
        LLVMGetVersion(&major,&minor,&patch);
        if(major!=20 || minor!=1 || patch!=2)
            fail("LLVM tile count requires LLVM 20.1.2");
        LLVMInitializeAMDGPUTargetInfo();
        LLVMInitializeAMDGPUTarget();
        LLVMInitializeAMDGPUTargetMC();
        LLVMInitializeAMDGPUAsmPrinter();
        LLVMTargetRef result=nullptr;
        char* diagnostic=nullptr;
        const auto failed=LLVMGetTargetFromTriple(target_triple,&result,&diagnostic);
        const auto message=own<LLVMDisposeMessage>(diagnostic);
        if(failed) fail("resolve the LLVM AMDGPU target",message.get());
        return result;
    }();
    return target;
}

void build_tile_count_ir(LLVMContextRef context,LLVMModuleRef module,unsigned depth_u,
                         const std::string& destination,const std::string& source) {
    const auto builder=own<LLVMDisposeBuilder>(LLVMCreateBuilderInContext(context));
    const auto void_type=LLVMVoidTypeInContext(context);
    const auto i32=LLVMInt32TypeInContext(context);
    const auto kernel_type=LLVMFunctionType(void_type,nullptr,0,false);
    const auto kernel=LLVMAddFunction(module,function_name,kernel_type);
    LLVMSetFunctionCallConv(kernel,LLVMAMDGPUKERNELCallConv);
    LLVMPositionBuilderAtEnd(builder.get(),LLVMAppendBasicBlockInContext(context,kernel,"entry"));

    // The empty asm blocks communicate live physical registers to LLVM. They emit no instructions.
    const auto read_type=LLVMFunctionType(i32,nullptr,0,false);
    const auto read_constraint="={"+source+"}";
    const auto read=LLVMGetInlineAsm(read_type,"",0,read_constraint.data(),read_constraint.size(),
                                     true,false,LLVMInlineAsmDialectATT,false);
    const auto effective_k=LLVMBuildCall2(builder.get(),read_type,read,nullptr,0,"effective_k");
    const auto tiles=LLVMBuildUDiv(builder.get(),effective_k,LLVMConstInt(i32,depth_u,false),"whole_tiles");

    LLVMTypeRef parameters[]={i32};
    const auto write_type=LLVMFunctionType(void_type,parameters,1,false);
    const auto write_constraint="{"+destination+"}";
    const auto write=LLVMGetInlineAsm(write_type,"",0,write_constraint.data(),write_constraint.size(),
                                      true,false,LLVMInlineAsmDialectATT,false);
    LLVMValueRef values[]={tiles};
    LLVMBuildCall2(builder.get(),write_type,write,values,1,"");
    LLVMBuildRetVoid(builder.get());
}

TileCountInstruction selected_instruction(std::string_view assembly,const std::string& destination,
                                          const std::string& source,unsigned expected_shift) {
    const auto symbol=assembly.find("\n"+std::string(function_name)+":");
    const auto start=symbol==assembly.npos?assembly.npos:assembly.find('\n',symbol+1);
    const auto end=start==assembly.npos?assembly.npos:assembly.find("\n\t.section",start);
    if(end==assembly.npos) fail("LLVM did not emit the tile-count helper body");

    std::istringstream lines(std::string(assembly.substr(start,end-start)));
    TileCountInstruction result{};
    bool terminated=false;
    for(std::string line;std::getline(lines,line);) {
        const auto first=line.find_first_not_of(" \t");
        if(first==line.npos || line[first]==';') continue;
        if(terminated) fail("LLVM emitted instructions after the tile-count helper terminator");
        if(line.substr(first)=="s_endpgm") {
            terminated=true;
            continue;
        }
        if(!result.opcode.empty()) fail("LLVM emitted more than one instruction for the tile count");
        std::istringstream fields(line);
        std::string actual_destination,actual_source,extra;
        if(!(fields>>result.opcode>>actual_destination>>actual_source>>result.shift) || (fields>>extra) ||
           result.opcode!="s_lshr_b32" || actual_destination!=destination+"," || actual_source!=source+"," ||
           result.shift!=expected_shift)
            fail("LLVM did not emit the expected scalar shift with the requested tile-count bindings",line.c_str());
    }
    if(!terminated || result.opcode.empty()) fail("LLVM emitted an incomplete tile-count helper");
    return result;
}

}

TileCountInstruction lower_llvm_tile_count(unsigned depth_u,unsigned destination,unsigned source) {
    if(depth_u<2 || !std::has_single_bit(depth_u))
        throw std::invalid_argument("LLVM tile count requires a reduction depth that is a power of two greater than one");
    // gfx950 has 102 numbered scalar registers. Higher encodings are reserved.
    if(destination>=102 || source>=102)
        throw std::invalid_argument("LLVM tile count requires numbered gfx950 scalar registers");

    const std::string destination_name="s"+std::to_string(destination);
    const std::string source_name="s"+std::to_string(source);
    const auto machine=own<LLVMDisposeTargetMachine>(
        LLVMCreateTargetMachine(amdgpu_target(),target_triple,"gfx950","+wavefrontsize64",
                                LLVMCodeGenLevelDefault,LLVMRelocDefault,LLVMCodeModelDefault));
    if(!machine) fail("create the LLVM gfx950 target machine");
    const auto context=own<LLVMContextDispose>(LLVMContextCreate());
    const auto module=own<LLVMDisposeModule>(LLVMModuleCreateWithNameInContext(function_name,context.get()));
    const auto data_layout=own<LLVMDisposeTargetData>(LLVMCreateTargetDataLayout(machine.get()));
    LLVMSetTarget(module.get(),target_triple);
    LLVMSetModuleDataLayout(module.get(),data_layout.get());
    build_tile_count_ir(context.get(),module.get(),depth_u,destination_name,source_name);

    char* verification_error=nullptr;
    const auto invalid=LLVMVerifyModule(module.get(),LLVMReturnStatusAction,&verification_error);
    const auto verification_message=own<LLVMDisposeMessage>(verification_error);
    if(invalid) fail("verify the LLVM tile-count IR",verification_message.get());

    char* emission_error=nullptr;
    LLVMMemoryBufferRef emitted=nullptr;
    const auto failed=LLVMTargetMachineEmitToMemoryBuffer(machine.get(),module.get(),LLVMAssemblyFile,
                                                          &emission_error,&emitted);
    const auto emission_message=own<LLVMDisposeMessage>(emission_error);
    const auto assembly=own<LLVMDisposeMemoryBuffer>(emitted);
    if(failed || !assembly) fail("emit LLVM tile-count instructions",emission_message.get());
    return selected_instruction({LLVMGetBufferStart(assembly.get()),LLVMGetBufferSize(assembly.get())},
                                destination_name,source_name,std::countr_zero(depth_u));
}

}
