// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <cstdint>
#include <cstdio>

extern "C" int stock_opcode(std::uint16_t, unsigned)
    asm("__real__ZN4llvm6AMDGPU11getMCOpcodeEtj");
extern "C" int cached_opcode(std::uint16_t, unsigned)
    asm("__wrap__ZN4llvm6AMDGPU11getMCOpcodeEtj");

int main() {
    constexpr unsigned generations = 24;
    constexpr unsigned opcodes = 65536;
    for (unsigned opcode = 0; opcode < opcodes; ++opcode) {
        const auto code = static_cast<std::uint16_t>(opcode);
        for (unsigned generation = 0; generation < generations; ++generation) {
            const auto expected = stock_opcode(code, generation);
            if (cached_opcode(code, generation) != expected ||
                cached_opcode(code, generation) != expected) {
                std::fprintf(stderr, "Mismatch for opcode %u generation %u\n", opcode, generation);
                return 1;
            }
        }
    }
    std::printf("Matched %u opcode/generation pairs and their repeated lookups\n", opcodes * generations);
}
