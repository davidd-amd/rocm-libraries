// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <time.h>

extern "C" int stock_opcode(std::uint16_t, unsigned)
    asm("__real__ZN4llvm6AMDGPU11getMCOpcodeEtj");
extern "C" int probe_opcode(std::uint16_t, unsigned)
    asm("__wrap__ZN4llvm6AMDGPU11getMCOpcodeEtj");

namespace {
double cpu_ms() {
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return now.tv_sec * 1000.0 + now.tv_nsec * 1e-6;
}
}

int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    const int repeats = std::atoi(argv[2]);
    if (repeats < 1)
        return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<std::uint64_t> trace;
    for (std::uint64_t key; input.read(reinterpret_cast<char*>(&key), sizeof(key));)
        trace.push_back(key);
    if (trace.empty() || !input.eof() || input.gcount() != 0)
        return 2;

    std::uint64_t expected = 0;
    for (const auto key : trace)
        expected += stock_opcode(static_cast<std::uint16_t>(key), static_cast<unsigned>(key >> 16));

    std::uint64_t actual = 0;
    const double started = cpu_ms();
    for (int iteration = 0; iteration < repeats; ++iteration)
        for (const auto key : trace)
            actual += probe_opcode(static_cast<std::uint16_t>(key), static_cast<unsigned>(key >> 16));
    const double done = cpu_ms();
    if (actual != expected * static_cast<unsigned>(repeats))
        return 1;
    std::printf("%.5f\n", (done - started) / repeats);
}
